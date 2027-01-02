/* fire VM in C: what the interpreter (vm_run.c) stands on - scopes, the classes as the runtime sees them (registration, layout, fields, statics), the
 * choice of a method or constructor, access checks, calls (frames, arguments, default values, nested runs) and
 * the callbacks of the runtime (destructors, ToString, lambdas a native calls, the exceptions the runtime makes). */

static const char* const g_vmOpNames[] = {
#define FIRE_OP(name, number, operands, feature) [number] = #name,   /* (a number no opcode has: NULL) */
#include "../tables/opcodes.def"
#undef FIRE_OP
};
static const char* const g_vmNativeNames[] = {
#define FIRE_NATIVE(index, name) name,
#include "../tables/natives.def"
#undef FIRE_NATIVE
};
#define VM_NNATIVES ((uint32_t)(sizeof g_vmNativeNames / sizeof g_vmNativeNames[0]))

/* The VM whose program runs (the runtime's callbacks - destructors, catch blocks, the exceptions it makes - have no context of their own; with fire threads,
 * one per thread). */
#ifndef FIRE_TLS_STRUCT   /* (else a part of g_vmTls: vm.h) */
static FIRE_TLS Vm* g_vmCur = NULL;   /* (the strand's: a fire thread has a Vm of its own - vm_threads.c) */
#endif
static const uint8_t g_vmUnwindStub[1] = { 255 };   /* the code of a frame whose entry (a safe point) started an unwinding, or whose call could not begin: it goes at once (vm_run.c) */

static void vmRun(Vm* vm, int32_t base);
static int vmUnwind(Vm* vm, int32_t base);
static bool vmResumedPlace(Vm* vm, bool called);
static bool vmLeavesSetter(Vm* vm);

FIRE_NORETURN static void vmUnsupported(const char* what, const char* name) {
    char text[300];
    snprintf(text, sizeof text, "the VM in C does not support %s%s%s yet", what, name ? " " : "", name ? name : "");
    fatal(text);
}

/* ---- scopes ---- */
/* A free scope is an empty one: no slot in use, both lists without a member (scLeave), and what never changes in the lists - the marks and links of `temp`, no holder - is
 * set once, when its memory is made. So a block costs a few stores, not two lists. */
static FIRE_NOINLINE VmScope* scMake(void) {
    VmScope* s = (VmScope*)fire_calloc(1, sizeof(VmScope));
    if (!s) outOfMemory();
    s->own = scopeList(0);
    s->temp = scopeList(0xFFFFFFFFu);
    s->temp.home = &s->own;
    return s;
}
FIRE_ALWAYS_INLINE FIRE_FN VmScope* scNew(Vm* vm, VmScope* parent) {
    VmScope* s = vm->freeScopes;
    if (FIRE_LIKELY(s != NULL)) vm->freeScopes = s->nextFree;
    else s = scMake();
    s->parent = parent;
    s->own.mark = poolMark();
    s->own.parent = parent ? &parent->own : NULL;   /* (TakeUpwards: a block scope goes to the scope around it, a call scope to the global scope) */
    s->own.depth = parent ? VM_SCOPE_LIST : 0;   /* (a scope of a call or block - not the global scope: vm_dangle.c) */
    return s;
}
static void scReserve(VmScope* s, uint32_t n) {
    if (n <= s->cap) return;
    {
        uint32_t cap = s->cap ? s->cap * 2 : 8;
        while (cap < n) cap *= 2;
        s->slots = (Value*)fire_realloc(s->slots, cap * sizeof(Value));
        if (!s->slots) outOfMemory();
        s->cap = cap;
    }
}
static void scDefine(VmScope* s, Value v) {
    retain(v);
    if (s->n < s->hi) { Value old = s->slots[s->n]; s->slots[s->n++] = v; release(old); return; }   /* (a global written before its declaration: the declaration's value counts) */
    if (s->n == s->cap) scReserve(s, s->n + 1);
    s->slots[s->n++] = v;
    s->hi = s->n;
}
static Value* scSlot(VmScope* s, uint32_t slot) {
    if (FIRE_UNLIKELY(slot >= s->hi)) { scReserve(s, slot + 1); while (s->hi <= slot) s->slots[s->hi++] = Undef(); }
    return &s->slots[slot];
}
/* `&x`, `ref x`: the address of a slot of the scope - its slots stay put from now on. Room for all the variables its code can still declare: growing would move them. */
static void scPin(VmScope* s, uint32_t slot, const VmChunk* c, uint8_t how) {
    uint32_t at, n, more = 4;   /* (the variable of a handler has a scope of its own) */
#ifdef VM_FUSED
    for (at = 0; at < c->ncode && (n = vmOpSize(c, at)) != 0; at += n) if (c->code[at] == OP_DeclareLocal) more++;
#else
    at = 0; n = 0;
    more += c->ncode / 2;
#endif
    s->pinned = how;
    scReserve(s, (slot + 1 > s->hi ? slot + 1 : s->hi) + more);
    (void)at; (void)n;
}
/* The scope ends: what it owns is destroyed (destructors run), its temporaries and slots let go. */
static FIRE_NOINLINE void scLeavePinned(Vm* vm, VmScope* s) {
    /* (a pointer to one of its slots may outlive it, `&x` returned: the slots stay where they are, with their values, until the program ends) */
    struct VmPinned* k = (struct VmPinned*)fire_malloc(sizeof *k);
    if (!k) outOfMemory();
    k->slots = s->slots; k->hi = s->hi; k->next = vm->pinned; vm->pinned = k;
    s->slots = NULL; s->cap = 0; s->pinned = 0;
    s->n = s->hi = 0;
}
FIRE_ALWAYS_INLINE FIRE_FN void scLeave(Vm* vm, VmScope* s) {
    if (FIRE_UNLIKELY(s->blocks != NULL)) scLeaveBlocks(vm, s);
    leave(&s->temp);
    leave(&s->own);
    if (FIRE_UNLIKELY(s->pinned == 1)) scLeavePinned(vm, s);
    else if (s->hi) {
        uint32_t i = 0;
        do { releaseQ(s->slots[i]); } while (++i < s->hi);
        s->n = s->hi = 0;
    }
    s->nnames = 0;
    s->nextFree = vm->freeScopes;
    vm->freeScopes = s;
}
/* The end of the program: the slots of left scopes that pointers could reach go. */
static void vmFreePinned(Vm* vm) {
    while (vm->pinned) {
        struct VmPinned* k = vm->pinned;
        uint32_t i;
        vm->pinned = k->next;
        for (i = 0; i < k->hi; i++) release(k->slots[i]);
        free(k->slots);
        free(k);
    }
}
/* The end of a strand: the memory of its free scopes. */
static void scFree(Vm* vm) {
    while (vm->freeScopes) { VmScope* s = vm->freeScopes; vm->freeScopes = s->nextFree; free(s->slots); free(s->names); free(s); }
#ifdef VM_FUSED
    while (vm->freeBlocks) { VmBlock* b = vm->freeBlocks; vm->freeBlocks = b->next; free(b); }
#endif
}
static VmScope* scAncestor(VmScope* s, uint32_t depth) { while (depth-- && s->parent) s = s->parent; return s; }

/* ---- classes as the runtime sees them ---- */
static VmClass* vmClassNamed(VmProgram* p, const char* name) { return name ? (VmClass*)fbMapGet(&p->classByName, name) : NULL; }
/* (a strand reads the main program's table: a fire plugin may have grown it after the strand began) */
static VmClass* vmClassOf(Vm* vm, uint32_t cls) { if (vm->top) vm = vm->top; return cls >= vm->firstId && cls - vm->firstId < vm->nids ? vm->byId[cls - vm->firstId] : NULL; }
static VmClass* vmClassOfValue(Vm* vm, Value v) { return v.kind == K_Class && leafAlive(v) ? vmClassOf(vm, asObj(v)->cls) : NULL; }   /* (a destroyed one: its memory may be gone - a thread sees what the main program destroyed) */
static const char* vmPlainName(const char* name, char* buf, size_t cap) {
    const char* tick = strchr(name, '`');
    size_t n = tick ? (size_t)(tick - name) : strlen(name);
    if (n >= cap) n = cap - 1;
    memcpy(buf, name, n);
    buf[n] = 0;
    return buf;
}

static void vmLayout(VmProgram* p, VmClass* c) {
    uint32_t i, n;
    if (c->layoutDone) return;
    c->layoutDone = true;
    if (c->base) vmLayout(p, c->base);
    n = (c->base ? c->base->nlayout : 0) + c->nfields;
    c->layout = (const char**)vmAlloc(&p->arena, (n + 1) * sizeof(char*));
    c->nlayout = 0;
    if (c->base) for (i = 0; i < c->base->nlayout; i++) c->layout[c->nlayout++] = c->base->layout[i];
    for (i = 0; i < c->nfields; i++) {
        uint32_t k;
        bool dup = false;
        for (k = 0; k < c->nlayout; k++) if (c->layout[k] == c->fields[i].name) dup = true;
        if (!dup) c->layout[c->nlayout++] = c->fields[i].name;
    }
}
/* What a class has under a name - a field's index in its objects, what its declaration says - is found by going through its lists; a class of a user interface has a
 * hundred fields, and a place in the code that sees many classes asks again and again (the inline cache keeps one). So the last answers are kept, by class and name (both
 * by their address; under the GIL, as the inline caches). vmMembersForget: a new program, a fire plugin. */
#ifdef FIRE_VM_SMALL
#define VM_MEMBERS 16
#else
#define VM_MEMBERS 1024
#endif
typedef struct VmMemberMemo { const VmClass* c; const char* name; const VmFieldInfo* info; VmClass* declaring; int32_t index; } VmMemberMemo;
static VmMemberMemo g_vmMembers[VM_MEMBERS];
static void vmMembersForget(void) { memset(g_vmMembers, 0, sizeof g_vmMembers); }
static FIRE_NOINLINE void vmMemberFind(VmMemberMemo* m, VmClass* c, const char* name) {
    uint32_t i;
    m->c = c; m->name = name;
    m->index = -1; m->info = NULL; m->declaring = NULL;
    for (i = 0; i < c->nlayout; i++) if (c->layout[i] == name) { m->index = (int32_t)i; break; }
    for (; c && !m->info; c = c->base)
        for (i = 0; i < c->nfinfo; i++) if (c->finfo[i].name == name) { m->info = &c->finfo[i]; m->declaring = c; break; }
    /* (a protected field declared once more is the same field: it is the one of the class that declares it first, for its code too) */
    if (m->info && m->info->access == 2)
        for (; c; c = c->base)
            for (i = 0; i < c->nfinfo; i++)
                if (c->finfo[i].name == name) { if (c->finfo[i].access != 2) return; m->declaring = c; break; }
}
FIRE_ALWAYS_INLINE FIRE_FN const VmMemberMemo* vmMemberOf(VmClass* c, const char* name) {
    VmMemberMemo* m = &g_vmMembers[(((uintptr_t)c >> 5) ^ ((uintptr_t)name >> 2) ^ ((uintptr_t)name >> 9)) & (VM_MEMBERS - 1)];
    if (FIRE_UNLIKELY(m->c != c || m->name != name)) vmMemberFind(m, c, name);
    return m;
}
static int32_t vmFieldIndex(VmClass* c, const char* name) { return vmMemberOf(c, name)->index; }
/* The FieldInfo of a field (the class that declares it: the nearest in the chain). */
static const VmFieldInfo* vmFieldInfo(VmClass* c, const char* name, VmClass** declaring) {
    const VmMemberMemo* m;
    if (!c) return NULL;
    m = vmMemberOf(c, name);
    if (declaring && m->info) *declaring = m->declaring;
    return m->info;
}
static int32_t vmStaticIndex(VmClass** owner, const char* name) {
    VmClass* c;
    for (c = *owner; c; c = c->base) {
        uint32_t i;
        for (i = 0; i < c->nstatic; i++) if (c->snames[i] == name) { *owner = c; return (int32_t)i; }
    }
    return -1;
}
static bool vmClassIs(VmClass* c, const char* name) {
    for (; c; c = c->base) {
        uint32_t i;
        if (c->name == name || strcmp(c->name, name) == 0) return true;
        for (i = 0; i < c->ninterfaces; i++) if (c->interfaces[i] && strcmp(c->interfaces[i], name) == 0) return true;
    }
    return false;
}
static int vmClassDistance(VmClass* c, const char* name) {
    int d = 0;
    for (; c; c = c->base, d++) if (strcmp(c->name, name) == 0) return d;
    return -1;
}

/* ---- the choice of a method ---- */
static bool vmAllTrailingDefaults(VmProto* p, int supplied) {
    int i;
    for (i = supplied; i < p->nparams; i++) if ((uint32_t)i >= p->ndefaults || !p->defaults[i]) return false;
    return true;
}
static const char* vmTypeAt(VmProto* p, int i) { return p->paramTypes && (uint32_t)i < p->nparamTypes ? p->paramTypes[i] : NULL; }
static const char* vmSigAt(VmProto* p, int i) { const char* s = p->paramSigs && (uint32_t)i < p->nparamTypes ? p->paramSigs[i] : NULL; return s ? s : ""; }
static const char* vmOpAt(VmProto* p, int i) { return p->paramOps && (uint32_t)i < p->nparamTypes ? p->paramOps[i] : NULL; }
static bool vmLoose(const char* d) { if (d && *d == '&') d++; return !d || !*d || d[0] == 'g'; }
static bool vmOverrides(VmProto* derived, VmProto* b) {
    int i;
    if (derived->nparams != b->nparams) return false;
    for (i = 0; i < derived->nparams; i++) {
        const char* x = vmTypeAt(derived, i);
        const char* y = vmTypeAt(b, i);
        if (vmLoose(x) || vmLoose(y)) continue;
        /* (the same full type: the kind and the signature behind it - `F(float a[])` beside `F(int a[])` of the base class is another overload) */
        if (strcmp(x, y) == 0) {
            const char* sx = vmSigAt(derived, i);
            const char* sy = vmSigAt(b, i);
            if (strcmp(sx, sy) == 0 || strchr(sx, '$') || strchr(sy, '$')) continue;   /* (`List<T>` of the base class is replaced by `List<int>`, as before) */
        }
        return false;
    }
    return true;
}
static VmCands* vmCandidates(VmProgram* p, VmClass* cls, const char* name, int argc) {
    VmCands* c;
    VmClass* rc;
    VmProto* tmp[64];
    VmClass* dtmp[64];
    VmProto* seen[256];
    uint32_t n = 0, nseen = 0, i, k;
    {   /* (the one asked for last stands in front) */
        VmCands* before = NULL;
        for (c = cls->cands; c; before = c, c = c->next)
            if (c->name == name && c->argc == argc) {
                if (before) { before->next = c->next; c->next = cls->cands; cls->cands = c; }
                return c;
            }
    }
    for (rc = cls; rc; rc = rc->base) {
        VmMethod* m = NULL;
        VmProto* fit[64];
        uint32_t nfit = 0;
        for (i = 0; i < rc->nmethods; i++) if (rc->methods[i].name == name) { m = &rc->methods[i]; break; }
        if (!m) continue;
        for (k = 0; k < m->nov; k++) {
            VmProto* q = m->ov[k];
            uint32_t s;
            bool over = false;
            if (!(q->nparams == argc || (q->nparams > argc && vmAllTrailingDefaults(q, argc)))) continue;
            for (s = 0; s < nseen && !over; s++) if (vmOverrides(seen[s], q)) over = true;
            if (!over && nfit < 64) fit[nfit++] = q;
        }
        /* (exact number of parameters first, then fewer parameters; stable) */
        for (i = 1; i < nfit; i++) {
            VmProto* x = fit[i];
            int kx = x->nparams == argc ? 0 : 1;
            k = i;
            while (k > 0) {
                VmProto* y = fit[k - 1];
                int ky = y->nparams == argc ? 0 : 1;
                if (ky > kx || (ky == kx && y->nparams > x->nparams)) { fit[k] = y; k--; } else break;
            }
            fit[k] = x;
        }
        for (i = 0; i < nfit && n < 64; i++) { tmp[n] = fit[i]; dtmp[n] = rc; n++; }
        for (k = 0; k < m->nov && nseen < 256; k++) seen[nseen++] = m->ov[k];
    }
    c = (VmCands*)vmAlloc(&p->arena, sizeof(VmCands));
    c->name = name; c->argc = argc; c->n = n;
    c->protos = (VmProto**)vmAlloc(&p->arena, (n + 1) * sizeof(VmProto*));
    c->declaring = (VmClass**)vmAlloc(&p->arena, (n + 1) * sizeof(VmClass*));
    memcpy(c->protos, tmp, n * sizeof(VmProto*));
    memcpy(c->declaring, dtmp, n * sizeof(VmClass*));
    if (n >= 2)
        for (i = 0; i < n && !c->runtimeChoice; i++) {
            int a;
            if (c->protos[i]->typeParamCount > 0) c->runtimeChoice = true;
            for (a = 0; a < argc && a < c->protos[i]->nparams; a++) { const char* t = vmTypeAt(c->protos[i], a); if (t && *t) c->runtimeChoice = true; }
        }
    c->next = cls->cands;
    cls->cands = c;
    return c;
}

/* (the scores: FIRE_OV_* of fire_rt.h - the generated code and the type checker score alike) */
enum { SC_NOMATCH = FIRE_OV_NOMATCH, SC_ANY = FIRE_OV_ANY, SC_GENERIC = FIRE_OV_GENERIC, SC_OBJECT = FIRE_OV_OBJECT, SC_IFACE = FIRE_OV_IFACE, SC_CLASS = FIRE_OV_EXACT, SC_EXACT = FIRE_OV_EXACT,
    SC_INT2FLOAT = FIRE_OV_INT2FLOAT, SC_INT2WORD = FIRE_OV_INT2WORD, SC_ENUM2INT = FIRE_OV_ENUM2INT, SC_UNDEF = FIRE_OV_UNDEF };
static bool vmFitsDeclared(Vm* vm, Value v, const char* spec, Value self, TArgs ctargs);
static int vmScore(Vm* vm, Value v, const char* d, Value owner, TArgs ctargs) {
    if (!d || !*d) return v.kind == K_Undefined ? SC_UNDEF : SC_ANY;
    if (v.kind == K_Undefined) return SC_UNDEF;
    switch (d[0]) {
        case 'k':
            /* (a value of an enum fits an `int` parameter only below a parameter of its enum: where nothing knew the type, the value becomes its number - SPEC 5.4.3) */
            if (!strcmp(d, "k:int")) return v.kind == K_Int ? (enumOf(v) ? SC_ENUM2INT : SC_EXACT) : SC_NOMATCH;
            if (!strcmp(d, "k:float")) return v.kind == K_Float ? SC_EXACT : v.kind == K_Int ? SC_INT2FLOAT : SC_NOMATCH;
            if (!strcmp(d, "k:bool")) return v.kind == K_Bool ? SC_EXACT : SC_NOMATCH;
            if (!strcmp(d, "k:char")) return v.kind == K_Char ? SC_EXACT : SC_NOMATCH;
            if (!strcmp(d, "k:string")) return v.kind == K_String ? SC_EXACT : SC_NOMATCH;
            if (!strcmp(d, "k:lambda")) return v.kind == K_Lambda ? SC_EXACT : SC_NOMATCH;
            if (!strcmp(d, "k:array")) return v.kind == K_Array || v.kind == K_Buffer ? SC_EXACT : SC_NOMATCH;
            /* (`class` takes an object, an array and a buffer - TYPING 2, as a declaration and `is of class`) */
            if (!strcmp(d, "k:class")) return v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer ? SC_OBJECT : SC_NOMATCH;
            if (!strcmp(d, "k:word")) return v.kind == K_Word ? SC_EXACT : v.kind == K_Int ? SC_INT2WORD : SC_NOMATCH;
            return SC_ANY;
        case 'c': {
            VmClass* c = vmClassOfValue(vm, v);
            int dist;
            if (!c || !leafAlive(v)) return SC_NOMATCH;
            dist = vmClassDistance(c, d + 2);
            return dist < 0 ? SC_NOMATCH : SC_CLASS - FIRE_OV_STEP * dist;
        }
        case 'i': {
            VmClass* c;
            char plain[128];
            vmPlainName(d + 2, plain, sizeof plain);
            if (fireIsEnumViewName(plain) && (v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String)) return SC_IFACE;   /* (IEnumerable, IReadOnlyList) */
            c = vmClassOfValue(vm, v);
            if (!c || !leafAlive(v)) return SC_NOMATCH;
            for (; c; c = c->base) { uint32_t i; for (i = 0; i < c->ninterfaces; i++) if (c->interfaces[i] && !strcmp(c->interfaces[i], d + 2)) return SC_IFACE; }
            return SC_NOMATCH;
        }
        case 'e': {   /* (an enum parameter: a value of exactly that enum - not a plain int, not another enum's value) */
            const FireEnum* e = enumOf(v);
            return e && !strcmp(e->name, d + 2) ? SC_EXACT : SC_NOMATCH;
        }
        case 'g':
            if (!d[1] || !d[2]) return SC_GENERIC;
            return vmFitsDeclared(vm, v, d + 2, owner, ctargs) ? SC_GENERIC : SC_NOMATCH;
    }
    return SC_ANY;
}
/* The score by the full type of the parameter (SPEC 5.4.3): the kind as before, then the test of its descriptor (`op`, the compiler's OverloadSigOf) -
 * an array by its element type, an object by its type arguments, a lambda by the number of its parameters, a number by its unit. */
typedef struct VmDemand VmDemand;
static int vmOvUnit(Vm* vm, Value v, const char* demand);
static int vmOvArray(Vm* vm, Value v, const char* type);
static bool vmTypeTextIsOf(Vm* vm, const char* name, const char* target);
static bool vmOvLamIsOf(void* ctx, const char* a, const char* b) { return vmTypeTextIsOf((Vm*)ctx, a, b); }
static int vmScoreFull(Vm* vm, Value v, const char* d, const char* op, Value owner, TArgs ctargs) {
    int base = vmScore(vm, v, d, owner, ctargs);
    if (base < 0 || v.kind == K_Undefined || !d || !*d) return base;
    if (d[0] == 'k') {
        if (!strcmp(d, "k:array")) {
            if (!op) return ovAnyArrayScore(v);
            if (op[0] == 'X') return ovUntypedArrayScore(v);
            if (op[0] == 'G') return base - FIRE_OV_OFPARAM;
            if (op[0] == 'A') return vmOvArray(vm, v, op + 1);
            return base;
        }
        if (!strcmp(d, "k:lambda")) {
            const char* text = op && op[0] == 'L' ? strchr(op, '|') : NULL;
            if (!op || op[0] != 'L') return base;
            /* (with the full signature of the lambda type; one that names a type parameter is ranked by the number of parameters) */
            if (text && !strstr(text + 1, "t:$")) return ovLambdaSigScore(v, atoi(op + 1), text + 1, NULL, NULL, vmOvLamIsOf, vm);
            return ovLambdaScore(v, atoi(op + 1));
        }
        if (!strcmp(d, "k:int") || !strcmp(d, "k:float")) {
            int penalty = op && op[0] == 'U' ? vmOvUnit(vm, v, op + 1) : ovUnitPenalty(v, 0, 0);
            return penalty < 0 ? SC_NOMATCH : base - penalty;
        }
        return base;
    }
    if ((d[0] == 'c' || d[0] == 'i') && op) {
        if (op[0] == 'N') return base - FIRE_OV_LOOSE;
        if (op[0] == 'D' || op[0] == 'P') {
            /* (an array, a buffer, a string as an enumeration: the parameter's check says whether its elements fit) */
            if (v.kind == K_Class && !vmFitsDeclared(vm, v, op + 1, owner, ctargs)) return SC_NOMATCH;
            return op[0] == 'P' ? base - FIRE_OV_OFPARAM : base;
        }
    }
    return base;
}
/* (`name`: the method, for the exception of a choice that fails for a reason of its own - vm->ovError, raised by the call) */
/* A call with named arguments (`f(1, size: 2)`; `names`: those of the last arguments, "size|color"): at[i] = the parameter of argument i. False: a name the
 * method does not have or that is given already, a parameter without a value - no candidate (vmNamedArgs says which). */
static bool vmNameMap(const VmProto* p, int argc, const char* names, int* at) {
    const char* s;
    int k = 1, i, j;
    bool given[64];
    for (s = names; *s; s++) if (*s == '|') k++;
    if (!p->paramNames || p->nparams > 64 || argc > 64 || k > argc || argc - k > p->nparams) return false;
    for (i = 0; i < p->nparams; i++) given[i] = i < argc - k;
    for (i = 0; i < argc - k; i++) at[i] = i;
    for (s = names; i < argc; i++) {
        const char* e = strchr(s, '|');
        size_t n = e ? (size_t)(e - s) : strlen(s);
        for (j = 0; j < p->nparams && (uint32_t)j < p->nparamNames; j++) if (p->paramNames[j] && strlen(p->paramNames[j]) == n && !strncmp(p->paramNames[j], s, n)) break;
        if (j >= p->nparams || (uint32_t)j >= p->nparamNames || given[j]) return false;
        given[j] = true;
        at[i] = j;
        s = e ? e + 1 : s + n;
    }
    for (i = 0; i < p->nparams; i++) if (!given[i] && !((uint32_t)i < p->ndefaults && p->defaults[i])) return false;
    return true;
}
static int vmSelect(Vm* vm, VmProto* const* cands, uint32_t n, const Value* args, int argc, Value owner, TArgs ctargs, int typeArgCount, const char* name) {
    int best = -1;
    int64_t bestScore = INT64_MIN;
    bool refs = false;
    uint32_t c;
    int ties[8], nties = 0, k, i;
    bool untyped = false;
    const char* names = vm->pendingArgNames;   /* (named arguments: each is scored at the parameter of its name) */
    int at[64], first = -1;
    if (argc > 64) names = NULL;
    for (i = 0; i < argc && i < 64; i++) at[i] = i;
    for (c = 0; c < n; c++) {
        VmProto* p = cands[c];
        int64_t total = 0;
        bool fits = true;
        if (typeArgCount > 0 && p->typeParamCount != typeArgCount) continue;   /* (`M<string>(x)`: a generic one is meant) */
        if (FIRE_UNLIKELY(names != NULL)) {
            if (!vmNameMap(p, argc, names, at)) continue;
            if (first < 0) first = (int)c;
        }
        for (i = 0; i < argc && (names || i < p->nparams); i++) {
            int q = names ? at[i] : i;
            const char* d = vmTypeAt(p, q);
            int s;
            if (d && d[0] == '&') {   /* (`ref`: the type of the variable, SPEC 5.4.3) */
                refs = true;
                s = isPtr(args[i]) ? ovRefScore(args[i], d + 1, vmSigAt(p, q), vmScoreFull(vm, ptrRead(args[i]), d + 1, vmOpAt(p, q), owner, p->typeParamCount > 0 ? ctargs : NULL)) : SC_NOMATCH;
            } else s = vmScoreFull(vm, derefArg(args[i]), d, vmOpAt(p, q), owner, p->typeParamCount > 0 ? ctargs : NULL);
            if (s < 0) { if (s == FIRE_OV_UNTYPED) untyped = true; fits = false; break; }
            total += s;
        }
        if (!fits) continue;
        if (total > bestScore) { best = (int)c; bestScore = total; nties = 0; }
        else if (total == bestScore && nties < 8) ties[nties++] = (int)c;
    }
    /* (no overload takes the call, and one refused an array without an element type: the exception asks for the cast) */
    if (best < 0 && untyped) { vm->ovError = 1; vm->ovErrorName = name; }
    else if (best < 0 && refs) {   /* (the first whose `ref` parameters have the types of the variables says what does not fit) */
        for (c = 0; c < n && best < 0; c++) {
            VmProto* p = cands[c];
            bool may = typeArgCount == 0 || p->typeParamCount == typeArgCount;
            if (may && names) may = vmNameMap(p, argc, names, at);
            for (i = 0; may && i < argc && (names || i < p->nparams); i++) {
                int q = names ? at[i] : i;
                const char* d = vmTypeAt(p, q);
                if (d && d[0] == '&') may = ovRefMay(args[i], d + 1, vmSigAt(p, q));
            }
            if (may) best = (int)c;
        }
        if (best < 0) { vm->ovError = 3; vm->ovErrorName = name; }
        return best;
    }
    /* (two overloads that differ in the types of a lambda type take the lambda alike: the run time knows it by the number of its parameters) */
    for (k = 0; k < nties && best >= 0; k++) {
        VmProto* p = cands[best];
        VmProto* q = cands[ties[k]];
        int at2[64];
        if (names && !(vmNameMap(p, argc, names, at) && vmNameMap(q, argc, names, at2))) continue;
        for (i = 0; i < argc && (names || (i < p->nparams && i < q->nparams)); i++) {
            int pi = names ? at[i] : i, qi = names ? at2[i] : i;
            const char* x = vmTypeAt(p, pi);
            const char* y = vmTypeAt(q, qi);
            if (args[i].kind == K_Lambda && x && y && !strcmp(x, "k:lambda") && !strcmp(y, "k:lambda") && *vmSigAt(p, pi) && *vmSigAt(q, qi) && strcmp(vmSigAt(p, pi), vmSigAt(q, qi)) != 0) {
                vm->ovError = 2; vm->ovErrorName = name;
            }
        }
    }
    return best < 0 ? first : best;
}
/* The method a call of `name` with these arguments reaches on an object of `cls` (NULL: none); `declaring`: the class that declares it. */
/* The candidate of the exact signature of a method reference (OverloadHint "\x02name\x1f argc\x1f params\x1f type params\x1f type...", SPEC 4.2.2):
 * the one with the same parameter count, type parameter count and descriptors - else one that overrides it (an untyped or generic parameter on either
 * side, vmOverrides); -1: none (the values choose as for any call). */
static bool vmLooseType(const char* d) { if (d && *d == '&') d++; return !d || !*d || d[0] == 'g'; }
static bool vmGenericType(const char* d) { if (*d == '&') d++; return *d == 'g'; }
static int vmExactCandidate(VmCands* c, const char* exact) {
    const char* types[64];
    char buf[1024];
    char* parts[70];
    int nparts = 0, nparams, tpc, pass, i;
    uint32_t k;
    size_t len = strlen(exact + 1);
    if (len >= sizeof buf) return -1;
    memcpy(buf, exact + 1, len + 1);
    parts[nparts++] = buf;
    for (i = 0; buf[i] && nparts < 70; i++) if (buf[i] == '\x1f') { buf[i] = 0; parts[nparts++] = buf + i + 1; }
    if (nparts < 4) return -1;
    nparams = atoi(parts[2]);
    tpc = atoi(parts[3]);
    if (nparams < 0 || nparams > 64 || nparts != 4 + nparams) return -1;
    for (i = 0; i < nparams; i++) types[i] = parts[4 + i];
    for (pass = 0; pass < 2; pass++)
        for (k = 0; k < c->n; k++) {
            VmProto* p = c->protos[k];
            bool same = p->nparams == nparams && p->typeParamCount == tpc;
            for (i = 0; same && i < nparams; i++) {
                const char* have = vmTypeAt(p, i);
                const char* want = types[i];
                const char* wantSig = strchr(want, '\x07');   /* (the full type: "<kind>\x07<signature>") */
                size_t wn = wantSig ? (size_t)(wantSig - want) : strlen(want);
                bool equal;
                if (!have) have = "";
                equal = strlen(have) == wn && memcmp(have, want, wn) == 0 && strcmp(vmSigAt(p, i), wantSig ? wantSig + 1 : "") == 0;
                if (pass == 0) same = equal || (vmGenericType(have) && vmGenericType(want) && (*have == '&') == (*want == '&'));
                else same = equal || vmLooseType(have) || vmLooseType(want);
            }
            if (same) return (int)k;
        }
    return -1;
}
static VmProto* vmFindMethodEx(Vm* vm, VmClass* cls, const char* name, int argc, const Value* args, Value self, VmClass** declaring, const char* exact) {
    VmCands* c = vmCandidates(vm->prog, cls, name, argc);
    int i = 0, explicitCount = vm->pendingExplicit ? (int)vm->pendingTArgsN : 0;
    vm->pendingExplicit = 0;
    vm->ovError = 0;
    if (c->n == 0) return NULL;
    if (exact && (i = vmExactCandidate(c, exact)) >= 0) {
        if (declaring) *declaring = c->declaring[i];
        return c->protos[i];
    }
    i = 0;
    if ((c->runtimeChoice || explicitCount > 0 || (vm->pendingArgNames && c->n > 1)) && args) {
        i = vmSelect(vm, c->protos, c->n, args, argc, self, vm->pendingTArgs, explicitCount, name);
        if (i < 0) {
            /* (nothing fits: the first candidate - of the named generic ones - whose checks report what does not fit) */
            uint32_t k;
            i = 0;
            if (explicitCount > 0) for (k = 0; k < c->n; k++) if (c->protos[k]->typeParamCount == explicitCount) { i = (int)k; break; }
        }
    }
    if (declaring) *declaring = c->declaring[i];
    if (FIRE_UNLIKELY(vm->ovError != 0)) vm->ovErrorFor = c->protos[i];
    return c->protos[i];
}
static VmProto* vmFindMethod(Vm* vm, VmClass* cls, const char* name, int argc, const Value* args, Value self, VmClass** declaring) {
    return vmFindMethodEx(vm, cls, name, argc, args, self, declaring, NULL);
}
static bool vmHasMethodNamed(VmClass* c, const char* name) {
    for (; c; c = c->base) { uint32_t i; for (i = 0; i < c->nmethods; i++) if (c->methods[i].name == name) return true; }
    return false;
}
static VmProto* vmFindCtorEx(Vm* vm, VmClass* c, int argc, const Value* args, const char* exact);
static VmProto* vmFindCtor(Vm* vm, VmClass* c, int argc, const Value* args) { return vmFindCtorEx(vm, c, argc, args, NULL); }
/* (`exact`: the constructor the type checker chose by a lambda type, the OverloadHint "\x02#new..." in front of `new` - NULL: the values choose) */
static VmProto* vmFindCtorEx(Vm* vm, VmClass* c, int argc, const Value* args, const char* exact) {
    uint32_t i, n = 0;
    VmProto* cands[64];
    vm->ovError = 0;
    if ((c->nxctors == 0 && !vm->pendingArgNames) || !args) {
        for (i = 0; i < c->nctors; i++) if (c->ctors[i].arity == argc) return c->ctors[i].p;
        {
            VmProto* best = NULL;
            for (i = 0; i < c->nctors; i++) {
                VmProto* p = c->ctors[i].p;
                if (p->nparams > argc && vmAllTrailingDefaults(p, argc) && (!best || p->nparams < best->nparams)) best = p;
            }
            return best;
        }
    }
    for (i = 0; i < c->nctors && n < 64; i++) { VmProto* p = c->ctors[i].p; if (p->nparams == argc || (p->nparams > argc && vmAllTrailingDefaults(p, argc))) cands[n++] = p; }
    for (i = 0; i < c->nxctors && n < 64; i++) { VmProto* p = c->xctors[i]; if (p->nparams == argc || (p->nparams > argc && vmAllTrailingDefaults(p, argc))) cands[n++] = p; }
    if (n == 0) return NULL;
    {   /* (exact first, then fewer parameters - stable) */
        uint32_t a, b;
        for (a = 1; a < n; a++) {
            VmProto* x = cands[a];
            b = a;
            while (b > 0) {
                VmProto* y = cands[b - 1];
                int kx = x->nparams == argc ? 0 : 1, ky = y->nparams == argc ? 0 : 1;
                if (ky > kx || (ky == kx && y->nparams > x->nparams)) { cands[b] = y; b--; } else break;
            }
            cands[b] = x;
        }
    }
    if (exact) {
        VmCands set;
        int k;
        memset(&set, 0, sizeof set);
        set.protos = cands; set.n = n;
        if ((k = vmExactCandidate(&set, exact)) >= 0) return cands[k];
    }
    {
        int k = vmSelect(vm, cands, n, args, argc, Undef(), NULL, 0, c->name);
        if (FIRE_UNLIKELY(vm->ovError != 0)) vm->ovErrorFor = cands[k < 0 ? 0 : k];
        return cands[k < 0 ? 0 : k];
    }
}

/* a value fits a declaration int/float/bool/... without converting it */
static bool vmKindFits(Value v, uint8_t required) {
    static const uint8_t kinds[] = { K_Bool, K_Int, K_Float, K_Char, K_String, K_Word };
    uint32_t tag = required & 0x1F;
    if (required == 0) return true;
    if (v.kind == K_Undefined) return !(required & 0x20);
    if (tag == 0 || tag > 6 || v.kind != kinds[tag - 1]) return false;
    if ((required & 0x80) && v.unit != 0) return false;
    return !(v.kind == K_Int && v.reserved != 0);
}
/* A typed specialization written in the class (`Add<int>`, SPEC 5.8.1) runs instead of the generic method when the object's type arguments are its
 * own and the arguments fit. */
static const char* vmTypeArgOf(Vm* vm, Value obj, const char* declaring, int k);
static const char* vmPlainTArg(const char* t);
static const char* vmBareTArg(Vm* vm, const char* t);
/* Are the type arguments of the object those of the specialization? `defined`: one of the object's says `defined` where the specialization does not. */
static bool vmSpecTypeFits(Vm* vm, const VmProto* sp, Value self, bool* defined) {
    uint32_t k;
    for (k = 0; k < sp->nspecArgs; k++) {
        const char* want = sp->specArgs ? sp->specArgs[k] : NULL;
        const char* have;
        if (want && !strcmp(want, "any")) continue;
        have = sp->specOwner ? vmTypeArgOf(vm, self, sp->specOwner, (int)k) : NULL;
        if (have && have[0] == '!' && want && want[0] != '!') { have++; *defined = true; }   /* (`Put<int>` is that of a `defined int` too) */
        if (!have || !want || strcmp(have, want) != 0) return false;
    }
    return true;
}
static VmProto* vmSpecializationFor(Vm* vm, VmProto* p, Value self, const Value* args, int argc) {
    uint32_t s;
    bool known = false;
    if (self.kind == K_Class && leafAlive(self) && p->nspecs <= 32) {   /* (which of them the type arguments of the object choose: kept for the last ones) */
        const void* ta = (const void*)objTArgs(asObj(self));
        if (p->specCls != asObj(self)->cls + 1 || p->specTArgs != ta) {
            p->specFits = p->specDefined = 0;
            for (s = 0; s < p->nspecs; s++) {
                bool defined = false;
                if (vmSpecTypeFits(vm, p->specs[s], self, &defined)) { p->specFits |= 1u << s; if (defined) p->specDefined |= 1u << s; }
            }
            p->specCls = asObj(self)->cls + 1;
            p->specTArgs = ta;
        }
        if (p->specFits == 0) return p;
        known = true;
    }
    for (s = 0; s < p->nspecs; s++) {
        VmProto* sp = p->specs[s];
        bool fits = sp->specArgs != NULL && argc == sp->nparams && (!known || ((p->specFits >> s) & 1u));
        bool defined = known && ((p->specDefined >> s) & 1u);
        int i;
        for (i = 0; fits && i < argc && i < 64; i++)
            fits = sp->specParamKinds && (uint32_t)i < sp->nspecParamKinds ? vmKindFits(args[i], sp->specParamKinds[i]) : !((sp->specDefinedMask >> i) & 1) || args[i].kind != K_Undefined;
        if (fits && !known) fits = vmSpecTypeFits(vm, sp, self, &defined);
        for (i = 0; fits && defined && i < argc; i++) if (args[i].kind == K_Undefined) fits = false;   /* (the general one refuses it: its parameter is the `T`) */
        if (fits) return sp;
    }
    return p;
}

static bool vmRawAdd(Vm* vm, VmProto* p, int drop, Value self);
/* ---- access: private only from the declaring class, protected from it and the classes derived from it ---- */
static bool vmAccessAllowed(VmChunk* caller, VmClass* declaring, uint8_t access) {
    VmClass* rc = caller ? caller->owner : NULL;
    if (access == 0) return true;
    if (!rc || !declaring) return false;
    if (strcmp(rc->name, "__Tests") == 0) return true;   /* (the driver of `forge test` calls the tests whatever their access, SPEC 5.1 "Access") */
    if (access == 1) return rc == declaring;
    for (; rc; rc = rc->base) if (rc == declaring) return true;
    return false;
}
static const char* vmAccessName(uint8_t access) { return access == 1 ? "private" : access == 2 ? "protected" : "public"; }
/* a proto's access as FieldInfo counts it (0 public, 1 private, 2 protected) */
static uint8_t vmProtoAccess(VmProto* p) { return p->access <= 1 ? 0 : (uint8_t)(p->access - 1); }
/* May the code of `caller` use the method `m` of `declaring`? A protected override belongs to the class that declares the member first (SPEC 5.1.1): the code of that class
 * calls it on every object, and the override runs. Looked for only where the class that declares the override says no. */
static bool vmMethodAllowed(VmChunk* caller, VmClass* declaring, VmProto* m) {
    uint8_t access = vmProtoAccess(m);
    const char* name = NULL;
    VmClass* rc;
    uint32_t i, k;
    if (vmAccessAllowed(caller, declaring, access)) return true;
    if (access != 2 || m->isStatic || !caller || !caller->owner || !declaring) return false;
    for (i = 0; i < declaring->nmethods && !name; i++) for (k = 0; k < declaring->methods[i].nov; k++) if (declaring->methods[i].ov[k] == m) name = declaring->methods[i].name;
    if (!name) return false;
    for (rc = declaring->base; rc; rc = rc->base) {
        VmProto* over = NULL;
        for (i = 0; i < rc->nmethods; i++)
            if (rc->methods[i].name == name) for (k = 0; k < rc->methods[i].nov && !over; k++) if (vmOverrides(m, rc->methods[i].ov[k])) over = rc->methods[i].ov[k];
        if (!over) continue;
        if (over->isStatic || vmProtoAccess(over) != 2) return false;
        if (vmAccessAllowed(caller, rc, 2)) return true;
    }
    return false;
}

/* ---- calls ---- */
static Value vmCallNested(Vm* vm, VmProto* p, int argc, const Value* args, Value self, uint8_t kind);

/* The way each argument goes in (CopyArgs, 4 bits each): 1 flat copy, 2 deep copy, 3 an address (a `ref` parameter keeps it), 4/7 the
 * result of a call - it belongs to the call when it lies freshly with the caller, 5 `take x`, 6 a claim of a setter, 8 `try take x`. */
/* (`refs`: the arguments - bit i - that go to a `ref` parameter) */
static void vmApplyCopyMask(Vm* vm, VmScope* s, uint64_t mask, uint32_t refs, int argc, VmScope* from, Value* held, uint8_t* nheld) {
    int i;
    for (i = 0; i < argc && i < 16; i++) {
        uint32_t bits = (uint32_t)(mask >> (4 * i)) & 15u;
        Value* a = &s->slots[i];
        if (bits == 0) continue;
        if (bits == 3) { if (!((refs >> i) & 1)) { Value v = ptrRead(*a); retain(v); release(*a); *a = v; } continue; }
        if (!ownedOf(*a) && bits != 1 && bits != 2) continue;
        switch (bits) {
            case 1: case 2: {
                Value c = copyValue(*a, bits == 2, &s->own);
                if (g_unwind.active) return;
                retain(c); release(*a); *a = c;
                break;
            }
            case 6:
                /* (a claim site of a setter, `Store(value)`: the value goes to the call if it still belongs to the setter call - its function scope) */
                if (from) {
                    VmScope* fb = from;
                    Owned* o = ownedOf(*a);
                    while (fb->parent && fb->parent != vm->global && fb->parent != vm->top->global) fb = fb->parent;
                    if (o && o->owner && (o->owner == &fb->own || o->owner->home == &fb->own) && takeAlive(*a)) takeToList(*a, &s->own);
                }
                if ((a->kind == K_Class || a->kind == K_Array || a->kind == K_Buffer) && ownedOf(*a) && ownedOf(*a)->owner == &s->own && *nheld < 6) held[(*nheld)++] = *a;
                break;
            case 4: case 7:
                if (from) { hoistFrom(*a, &from->temp, &s->own); }
                if ((a->kind == K_Class || a->kind == K_Array || a->kind == K_Buffer) && ownedOf(*a) && ownedOf(*a)->owner == &s->own && *nheld < 6) held[(*nheld)++] = *a;
                break;
            case 5:
                if (takeAlive(*a)) takeToList(*a, &s->own);
                if ((a->kind == K_Class || a->kind == K_Array || a->kind == K_Buffer) && ownedOf(*a) && ownedOf(*a)->owner == &s->own && *nheld < 6) held[(*nheld)++] = *a;
                break;
            case 8:
                /* `f(try take x)`: only when the caller owns x - a scope of its call (the global scope only for the top level), or its `this` */
                if (from && ownedOf(*a) && ownedOf(*a)->owner && vm->nframes > 0) {
                    Owned* o = ownedOf(*a);
                    VmFrame* cf = &vm->frames[vm->nframes - 1];
                    VmScope* sc;
                    bool owns = cf->self.kind == K_Class && leafAlive(cf->self) && o->owner->holder == &asObj(cf->self)->h;
                    for (sc = from; sc && !owns; sc = sc->parent) {
                        if (sc == vm->global && !(cf->kind == FR_TOP && !vm->isStrand)) break;
                        OwnList* lists[64];
                        int k, nl = scLists(sc, lists, 0, 64);
                        for (k = 0; k < nl; k++) if (o->owner == lists[k] || o->owner->home == lists[k]) owns = true;
                        if (sc == vm->global) break;
                    }
                    if (owns) takeToList(*a, &s->own);
                }
                break;
            default: break;
        }
    }
}

/* Pushes the frame of a call of `p`: its arguments are the top `argc` values of the stack (they become slots 0.. of its scope; the callee holds its own -
 * retain, like the generated code), `drop` values below them go as well (the callee or the receiver). */
/* A call with named arguments (`f(1, size: 2)`): the positional arguments first, each named one at the parameter of its name; the
 * parameters that got none are `missing` (their default values follow). False: the ArgumentException is set. */
static bool vmNamedArgs(VmProto* p, VmScope* s, int argc, const char* names, uint64_t* missing) {
    Value tmp[64];
    bool given[64];
    const char* at[64];
    size_t len[64];
    int k = 0, positional, i, j;
    char text[300];
    const char* c = names;
    for (;;) {
        const char* e = strchr(c, '|');
        if (k < 64) { at[k] = c; len[k] = e ? (size_t)(e - c) : strlen(c); k++; }
        if (!e) break;
        c = e + 1;
    }
    positional = argc - k;
    if (!p->paramNames || p->nparams > 64) { fireError("ArgumentException", "Named arguments need a method whose parameters have names."); return false; }
    if (positional > p->nparams || positional < 0) {
        snprintf(text, sizeof text, "Wrong number of arguments: expected %d, got %d.", p->nparams, argc);
        fireError("ArgumentException", text);
        return false;
    }
    for (i = 0; i < p->nparams; i++) { given[i] = false; tmp[i] = Undef(); }
    for (i = 0; i < positional; i++) { tmp[i] = s->slots[i]; given[i] = true; }
    for (j = 0; j < k; j++) {
        int found = -1;
        for (i = 0; i < p->nparams && (uint32_t)i < p->nparamNames; i++)
            if (p->paramNames[i] && strlen(p->paramNames[i]) == len[j] && !strncmp(p->paramNames[i], at[j], len[j])) { found = i; break; }
        if (found < 0 || given[found]) {
            snprintf(text, sizeof text, found < 0 ? "There is no parameter '%.*s'." : "The parameter '%.*s' is given twice.", (int)len[j], at[j]);
            fireError("ArgumentException", text);
            return false;
        }
        tmp[found] = s->slots[positional + j];
        given[found] = true;
    }
    for (i = 0; i < p->nparams; i++) {
        if (given[i]) continue;
        if (!((uint32_t)i < p->ndefaults && p->defaults[i])) {
            snprintf(text, sizeof text, "The parameter '%s' has no value (and no default value).", (uint32_t)i < p->nparamNames && p->paramNames[i] ? p->paramNames[i] : "?");
            fireError("ArgumentException", text);
            return false;
        }
        *missing |= (uint64_t)1 << i;
    }
    for (i = 0; i < p->nparams; i++) s->slots[i] = tmp[i];
    s->n = s->hi = (uint32_t)p->nparams;
    return true;
}

/* The guards of the VM (vm.h VM_FRAMES_SOFT, fire_rt.h "The guards"): a pending OutOfMemoryException, the C stack in its reserve (the runtime's
 * fire_guardTrip), the frames or the operand stack past their soft limits - the StackOverflowException (the limits are the hard ones until a catch block
 * ends: fire_vmGuardCaught); past the hard ones the program ends. The result of the throw (undefined with the unwinding started, or what `resume` gave). */
static Value vmGuardTrip(Vm* vm) {
    if ((g_guard & FIRE_GUARD_OOM) || FIRE_STACK_LOW()) return fire_guardTrip();
    if (vm->nframes < vm->frameLimit && vm->sp < vm->spLimit) return Undef();
    if (g_guard & FIRE_GUARD_FRAMES) fire_crash("Stack overflow: the stack ran out while a StackOverflowException was being handled.");
    g_guard |= FIRE_GUARD_FRAMES;
    vm->frameLimit = VM_FRAMES_HARD;
    vm->spLimit = VM_SP_HARD;
    return fireError("StackOverflowException", "Stack overflow: the calls are nested too deeply.");
}
void fire_vmGuardCaught(void) {
    Vm* vm = g_vmCur;
    if (vm) { vm->frameLimit = VM_FRAMES_SOFT; vm->spLimit = VM_SP_SOFT; }
}
/* A run of fire code from C needs `argc` places on the operand stack and some C stack: true when it has them, else the StackOverflowException is thrown. */
static bool vmRoom(Vm* vm, int argc) {
    if (FIRE_LIKELY(vm->sp + (uint32_t)argc + 64 <= vm->spLimit) && !FIRE_STACK_LOW()) return true;
    if (vm->sp + (uint32_t)argc + 64 > VM_STACK) {   /* (no room at all, not even for the exception: a hard limit) */
        if (g_guard & FIRE_GUARD_FRAMES) fire_crash("Stack overflow: the operand stack of the VM ran out while a StackOverflowException was being handled.");
        g_guard |= FIRE_GUARD_FRAMES;
        vm->frameLimit = VM_FRAMES_HARD;
        vm->spLimit = VM_SP_HARD;
        fireError("StackOverflowException", "Stack overflow: the calls are nested too deeply.");
        return false;
    }
    if (vm->sp + (uint32_t)argc + 64 > vm->spLimit) {
        if (g_guard & FIRE_GUARD_FRAMES) return true;   /* (handling one already: the hard limit above decides) */
        g_guard |= FIRE_GUARD_FRAMES;
        vm->frameLimit = VM_FRAMES_HARD;
        vm->spLimit = VM_SP_HARD;
        fireError("StackOverflowException", "Stack overflow: the calls are nested too deeply.");
        return !g_unwind.active;
    }
    fire_guardTrip();
    return !g_unwind.active;
}

/* the arguments of a call that go to a `ref` parameter of `p`: the parameters themselves, with names those of the names */
static uint32_t vmArgRefs(Vm* vm, const VmProto* p, int argc) {
    uint32_t refs = 0;
    int at[64], i;
    if (FIRE_LIKELY(vm->pendingArgNames == NULL) || !vmNameMap(p, argc, vm->pendingArgNames, at)) return (uint32_t)p->refMask;
    for (i = 0; i < argc && i < 32; i++) if (at[i] < 32 && ((p->refMask >> at[i]) & 1)) refs |= (uint32_t)1 << i;
    return refs;
}
static void vmPushCall(Vm* vm, VmProto* p, int argc, int drop, Value self, uint8_t kind) {
    VmFrame* f;
    VmScope* s;
    int i, n;
    uint64_t missing = 0;
    bool named = false, bad = false;
    Value held[6];
    uint8_t nheld = 0;
    VmProto* asked = p;
    if (FIRE_UNLIKELY(p->aside != 0)) {
        if ((p->aside & 2) && argc == 1 && kind == FR_CALL && vmRawAdd(vm, p, drop, self)) return;
        if (p->nspecs != 0 && self.kind == K_Class && !vm->pendingArgNames) p = vmSpecializationFor(vm, p, self, vm->stack + vm->sp - argc, argc);
    }
    n = argc > p->nparams ? argc : p->nparams;
    VmScope* from = vm->nframes > 0 ? vm->frames[vm->nframes - 1].scope : NULL;
    /* the guards (vmGuardTrip): the frames, the operand stack, the C stack, a pending OutOfMemoryException - thrown once the frame is there */
    bool trip = vm->nframes >= vm->frameLimit || vm->sp + (uint32_t)n >= vm->spLimit || FIRE_STACK_LOW();
    if (FIRE_UNLIKELY(vm->nframes >= VM_FRAMES)) fire_crash("Stack overflow: the VM ran out of frames.");
    if (FIRE_UNLIKELY(!p->chunk->fused)) vmPrepare(vm->prog, p->chunk, (uint32_t)p->nparams + p->captures, false);   /* (the first call) */
    p->quick = p->aside == 0 && p->typeParamCount <= 0;
    s = scNew(vm, vm->global);
    scReserve(s, (uint32_t)n + 4);
    for (i = 0; i < argc; i++) { Value a = vm->stack[vm->sp - (uint32_t)argc + (uint32_t)i]; retain(a); s->slots[i] = a; }
    s->n = s->hi = (uint32_t)argc;
    if (FIRE_UNLIKELY(vm->copyMask != 0)) {
        uint64_t mask = vm->copyMask;
        vm->copyMask = 0;
        vmApplyCopyMask(vm, s, mask, vmArgRefs(vm, p, argc), argc, from, held, &nheld);
    }
    if (FIRE_UNLIKELY(vm->pendingArgNames != NULL)) {
        const char* names = vm->pendingArgNames;
        vm->pendingArgNames = NULL;
        named = true;
        bad = !vmNamedArgs(p, s, argc, names, &missing);
    }
    vm->sp -= (uint32_t)(argc + drop);
    f = &vm->frames[vm->nframes++];
    f->chunk = p->chunk;
    f->ip = p->chunk->code;
    f->scope = s;
    f->base = s;
    f->self = self;
    f->proto = p;
    f->ctargs = p->typeParamCount > 0 ? vm->pendingTArgs : NULL;
    if (p->typeParamCount > 0 || vm->pendingTArgsFor == 1) { vm->pendingTArgs = NULL; vm->pendingTArgsFor = 0; }
    vm->pendingExplicit = 0;
    f->spBase = vm->sp;
    f->kind = kind;
    f->catchEnded = 0;
    f->retMode = RM_PUSH;
    f->after = Undef();
    f->rec = NULL;
    f->frzInit = NULL;
    f->nfin = vm->nfin;
    f->nheld = nheld;
    f->holdTo = vm->holdNext;
    vm->holdNext = NULL;
    f->accBase = g_acc.top;
    for (i = 0; i < nheld; i++) f->held[i] = held[i];
    if (FIRE_UNLIKELY(vm->ovError != 0)) {   /* (the choice of this call found no overload for a reason of its own: its exception - SPEC 5.4.3) */
        uint8_t why = vm->ovError;
        vm->ovError = 0;
        if (asked == vm->ovErrorFor) {
            vm->traceSkip = 1;   /* (the call did not begin: its frame is not in the trace) */
            vm->callFails = true;
            if (why == 1) ovUntypedArrayError(vm->ovErrorName); else if (why == 3) ovRefError(vm->ovErrorName); else ovLambdaTieError(vm->ovErrorName);
            vm->traceSkip = 0;
            vm->callFails = g_unwind.active && g_unwind.kind == UW_RESUMED;
            vm->callGives = Undef();
            f->ip = g_vmUnwindStub;
            return;
        }
    }
    if (FIRE_UNLIKELY(trip)) {
        vm->traceSkip = 1;
        vmGuardTrip(vm);
        vm->traceSkip = 0;
        if (g_unwind.active) { f->ip = g_vmUnwindStub; return; }
    }
    if (FIRE_UNLIKELY(named)) {
        if (bad) { vm->callFails = g_unwind.active && g_unwind.kind == UW_RESUMED; vm->callGives = Undef(); f->ip = g_vmUnwindStub; return; }
        /* (the parameters a named call left out: their default values) */
        for (i = 0; i < p->nparams; i++) {
            Value v;
            Owned* o;
            if (!((missing >> i) & 1)) continue;
            v = vmCallNested(vm, p->defaults[i], 0, NULL, self, FR_NESTED);
            if (g_unwind.active) { f->ip = g_vmUnwindStub; return; }
            s->slots[i] = v;
            o = ownedOf(v);
            if (o && !o->owner) ownLink(&s->own, o);
        }
        argc = p->nparams;
    }
    /* missing arguments: their default values (a function of their own, run nested), else undefined */
    for (i = argc; i < p->nparams; i++) {
        VmProto* d = (uint32_t)i < p->ndefaults ? p->defaults[i] : NULL;
        Value v = Undef();
        if (d) {
            v = vmCallNested(vm, d, 0, NULL, self, FR_NESTED);
            if (g_unwind.active) { s->slots[s->n++] = Undef(); s->hi = s->n; continue; }
        }
        /* (the slot takes the count of the trip; what has no owner belongs to the call) */
        s->slots[s->n++] = v;
        s->hi = s->n;
        if (d) { Owned* o = ownedOf(v); if (o && !o->owner) ownLink(&s->own, o); }
    }
    /* the safe point at a function's entry (CppGenerator: pollSignals - the GIL now and then, leave/terminate): an unwinding it starts takes the new
     * frame with it at once */
    if (FIRE_UNLIKELY(pollSignals())) f->ip = g_vmUnwindStub;
}

/* The handlers of the frame that are still registered (a `return` in a `try`) go. */
static void vmCatchFn(void* ctx, uint32_t ci, Value e);
static void vmUnhandledFn(void* ctx, uint32_t ci, Value e);
static void vmDropHandlers(Vm* vm, int32_t frame) {
    (void)vm;
    while (g_handlers && g_handlers->fn == vmCatchFn && ((VmHandlerRec*)g_handlers)->frame >= frame) {
        VmHandlerRec* r = (VmHandlerRec*)g_handlers;
        popHandler();
        free(r);
    }
}

/* A throw stepped over the `try` blocks from `top` up to the one that takes it (throwValueR): their handlers are not registered while that catch block runs. They go
 * with their frames - or, the frame goes on behind an outer `try`, at the landing there; a `resume` registers them again. */
static bool vmStepOver(Handler* top, Handler* to) {
    Handler* h;
    if (to->fn == vmUnhandledFn) return false;
    for (h = top; h != to; h = h->prev) {
        VmHandlerRec* r = (VmHandlerRec*)h;   /* (every other handler takes everything) */
        r->stepped = true;
        r->nextStepped = r->vm->stepped;
        r->vm->stepped = r;
    }
    return true;
}
/* (`top`: the handlers that are registered again - also those that a later throw, out of the catch block that ends now, stepped over) */
static void vmStepBack(Handler* top) {
    Vm* vm = g_vmCur;
    VmHandlerRec** at;
    if (!vm || !vm->stepped) return;
    for (; top; top = top->prev) if (top->fn == vmCatchFn) ((VmHandlerRec*)top)->stepped = false;
    for (at = &vm->stepped; *at;) { if ((*at)->stepped) at = &(*at)->nextStepped; else *at = (*at)->nextStepped; }
}
/* The stepped over handlers of the frame `from` and of those above it: nothing comes back to them */
static void vmFreeStepped(Vm* vm, int32_t from) {
    VmHandlerRec** at = &vm->stepped;
    while (*at) {
        VmHandlerRec* r = *at;
        if (r->frame < from) { at = &r->nextStepped; continue; }
        *at = r->nextStepped;
        free(r);
    }
}

/* The end of a frame of a frozen object's constructor: the frozen object is no longer being constructed. */
static void vmFrzInitEnd(VmFrame* f) {
    FrzInit** p;
    if (!f->frzInit) return;
    if (g_frzInit == f->frzInit) g_frzInit = f->frzInit->next;   /* (the innermost one, as a rule) */
    else for (p = &g_frzInit; *p; p = &(*p)->next) if (*p == f->frzInit) { *p = f->frzInit->next; break; }
    f->frzInit = NULL;
}

/* The scope of a catch block dies after the scopes of the throw site (SPEC 2.3, like a native build: CppGenerator DeferCatchRelease): what its handler
 * kept of it goes when the owner's scope of the try is reached - at the landing, or (a catch left by another exception) when the owner leaves past it. */
static void vmLeaveDeferred(Vm* vm, VmHandlerRec* r) {
    VmScope* d = r->deferred;
    if (d) { r->deferred = NULL; scLeave(vm, d); }
}
/* (`f` leaves the scope `s`, or is back at it. Only for the frame that owns the try: the frame of a catch block above it ends at the same scope, but the scopes of
 * the throw site below are still there then.) */
static void vmLeaveDeferredAt(Vm* vm, const VmFrame* f, VmScope* s) {
    VmHandlerRec* r;
    for (r = vm->dead; r; r = r->nextDead) if (r->deferred && r->scope == s && f == &vm->frames[r->frame]) vmLeaveDeferred(vm, r);
}

/* Leaves the scopes of the frame down to `stop` (excluded). */
static void vmLeaveTo(Vm* vm, VmFrame* f, VmScope* stop) {
    while (f->scope != stop && f->scope) {
        VmScope* s = f->scope;
        if (FIRE_UNLIKELY(vm->dead != NULL)) vmLeaveDeferredAt(vm, f, s);
        f->scope = s->parent;
        if (FIRE_UNLIKELY(f->nheld) && s == f->base) {
            /* (what the call took over from its caller dies after the call's locals - the generated code: the argument list goes after the callee) */
            uint32_t i;
            for (i = 0; i < f->nheld; i++) {
                Owned* o = leafAlive(f->held[i]) ? ownedOf(f->held[i]) : NULL;
                if (o && o->owner == &s->own) { ownUnlink(o); ownLink(f->holdTo ? f->holdTo : &s->own, o); }
            }
            f->nheld = 0;
            f->holdTo = NULL;
        }
        scLeave(vm, s);
    }
    if (FIRE_UNLIKELY(vm->dead != NULL) && f->scope) vmLeaveDeferredAt(vm, f, f->scope);
}
static VmScope* vmStopOf(Vm* vm, VmFrame* f) {
    if (f->kind == FR_TOP) return vm->global;
    if (f->kind == FR_CATCH) return f->rec->scope;
    return f->base->parent;
}

/* `return v` of the top frame. True: the run goes on; false: the frame was the base of the run. */
static bool vmReturn(Vm* vm, Value r, int32_t base) {
    VmFrame* f = &vm->frames[vm->nframes - 1];
    OwnList* lists[64];
    int n = 0;
    VmScope* s;
    VmScope* stop = vmStopOf(vm, f);
    uint8_t kind = f->kind, mode = f->retMode;
    Value self = f->self, after = f->after;
    vmDropHandlers(vm, vm->nframes - 1);
    /* what the call returns does not die with its scopes: it goes to the caller (SPEC 2.3) */
    for (s = f->scope; s && s != stop; s = s->parent) n = scLists(s, lists, n, 64);
    if (n) transferTree(r, lists, n);
    retain(r);   /* (the count for the trip; the caller adopts it) */
    vm->sp = f->spBase;
    vm->nfin = f->nfin;
    if (FIRE_UNLIKELY(g_acc.top > f->accBase) && f->kind != FR_CATCH) g_acc.top = f->accBase;   /* (what the call remembered of its accessors' `this`) */
    vmFrzInitEnd(f);
    vmLeaveTo(vm, f, stop);
    vm->nframes--;
    switch (kind) {
        case FR_CTOR:
            release(r);
            if (mode != RM_DROP) vm->stack[vm->sp++] = self;
            break;
        case FR_NESTED:
            vm->ret = r;
            break;
        default: {
            VmFrame* caller = &vm->frames[vm->nframes - 1];
            if (mode == RM_PUSH) vm->stack[vm->sp++] = r;
            else if (mode == RM_VALUE) vm->stack[vm->sp++] = after;
            adopt(r, &caller->scope->temp);
            break;
        }
    }
    return vm->nframes > base;
}

/* A function run from C (a destructor, a default value, an exception the runtime makes, a lambda a native calls): its result, or undefined with the
 * unwinding state set when it ended with an exception. */
static Value vmCallNested(Vm* vm, VmProto* p, int argc, const Value* args, Value self, uint8_t kind) {
    int i;
    int32_t base;
    if (!vmRoom(vm, argc)) return Undef();
    for (i = 0; i < argc; i++) vm->stack[vm->sp++] = args[i];
    vmPushCall(vm, p, argc, 0, self, kind);
    base = vm->nframes - 1;
    vm->ret = Undef();
    vmRun(vm, base);
    if (g_unwind.active) return Undef();
    if (kind == FR_CTOR) { vm->sp--; return self; }
    return vm->ret;
}

/* ---- what the runtime calls back ---- */
/* runDestructors (the descriptor's destroy): the destructors of the object's class chain, derived class first. */
static void vmDestroyObj(Obj* o) {
    Vm* vm = g_vmCur;
    VmClass* c = vmClassOf(vm, o->cls);
    Value self = ObjV(o);
    for (; c; c = c->base)
        if (c->dtor) {
            Value r = vmCallNested(vm, c->dtor, 0, NULL, self, FR_NESTED);
            if (g_unwind.active) return;
            release(r);
        }
}
/* The descriptor's toString: the class's ToString(). */
static Value vmToString(Value self) {
    Vm* vm = g_vmCur;
    VmClass* c = vmClassOf(vm, asObj(self)->cls);
    VmProto* m = c ? vmFindMethod(vm, c, vmName(vm->prog, "ToString"), 0, NULL, self, NULL) : NULL;
    if (!m) return Undef();
    return vmCallNested(vm, m, 0, NULL, self, FR_NESTED);   /* (counted for the trip: userToString adopts it) */
}
/* `Takes.Children` of an object that implements IEnumerable takes its items (SPEC 2.2, the generated fire_enumerateItems): its enumerator
 * (GetEnumerator, MoveNext, GetCurrent) runs, each item goes to `sink`. False: not enumerable, or an exception ended the enumeration. */
static Value vmCallMethod0(Vm* vm, Value self, const char* name, OwnList* list, bool* ok) {
    VmClass* c = vmClassOfValue(vm, self);
    VmProto* m = c ? vmFindMethod(vm, c, vmName(vm->prog, name), 0, NULL, self, NULL) : NULL;
    Value r;
    *ok = false;
    if (!m) return Undef();
    r = vmCallNested(vm, m, 0, NULL, self, FR_NESTED);
    if (g_unwind.active) return Undef();
    adopt(r, list);
    *ok = true;
    return r;
}
static bool vmEnumerateItems(Value obj, OwnList* list, void (*sink)(Value, void*), void* ctx) {
    Vm* vm = g_vmCur;
    VmClass* c = vm ? vmClassOfValue(vm, obj) : NULL;
    VmClass* k;
    bool enumerable = false, ok;
    Value e;
    for (k = c; k && !enumerable; k = k->base) {
        uint32_t i;
        for (i = 0; i < k->ninterfaces; i++)
            if (k->interfaces[i] && (!strcmp(k->interfaces[i], "IEnumerable") || !strncmp(k->interfaces[i], "IEnumerable`", 12))) enumerable = true;
    }
    if (!enumerable) return false;
    e = vmCallMethod0(vm, obj, "GetEnumerator", list, &ok);
    if (!ok || e.kind != K_Class) return false;
    for (;;) {
        Value more = vmCallMethod0(vm, e, "MoveNext", list, &ok), cur;
        if (!ok) return false;
        if (!(more.kind == K_Bool && more.i)) break;
        cur = vmCallMethod0(vm, e, "GetCurrent", list, &ok);
        if (!ok) return false;
        sink(cur, ctx);
    }
    return true;
}
/* A lambda of the VM that the runtime (a native) calls: the proto rides as the hidden last capture. */
static VmProto* vmLamProto(Lam* l) { return (VmProto*)(uintptr_t)lamCaps(l)[l->ncaps - 1].i; }
static Value vmLamThunk(Value lam, const Value* args);
static void vmLamEnter(Vm* vm, Lam* l);

/* An exception object of the program by the name of its class, made with its constructor of `argc` arguments, owned by the global scope (the generated
 * makeDivideError, makeClassError, ...). Undefined when the program has no such class. */
static Value vmMakeException(const char* cls, int argc, const Value* args) {
    Vm* vm = g_vmCur;
    VmClass* c;
    VmProto* ctor;
    Value o;
    UnwindState saved;
    if (!vm) return Undef();
    c = vmClassNamed(vm->prog, vmName(vm->prog, cls));
    if (!c) return Undef();
    ctor = vmFindCtor(vm, c, argc, args);
    o = newObject(c->id, c->nlayout, g_globalOwn);
    saved = g_unwind;
    clearUnwind();
    vm->copyMask = 0;   /* (thrown by a call that does not start: its CopyArgs are not for this constructor) */
    if (ctor) vmCallNested(vm, ctor, argc, args, o, FR_CTOR);
    g_unwind = saved;
    if (FIRE_UNLIKELY(g_dbgArmed)) vmDbgSnapshot(vm);   /* (the runtime throws it: a debugger that stops there sees the frames - vm_debug.c) */
    return o;
}
Value makeDivideError(Value message) { return vmMakeException("DivideByZeroException", 1, &message); }
Value makeDestroyedError(Value message) { return vmMakeException("DestroyedException", 1, &message); }
Value makeAccessError(Value message) { return vmMakeException("AccessDeniedException", 1, &message); }
Value makeReflectError(Value message) { return vmMakeException("ReflectionException", 1, &message); }
Value makeUnitError(Value message, Value expected, Value actual) { Value a[3]; a[0] = message; a[1] = expected; a[2] = actual; return vmMakeException("UnitMismatchException", 3, a); }
Value makeSandboxError(Value message, Value capability, Value native) { Value a[3]; a[0] = message; a[1] = capability; a[2] = native; return vmMakeException("SandboxException", 3, a); }
Value makeIndexError(Value message, int64_t index, int64_t length) { Value a[3]; a[0] = message; a[1] = IntNative(index); a[2] = IntNative(length); return vmMakeException("IndexOutOfBoundsException", 3, a); }
/* `fireError("Class", "text")` (a native of a package - over the C ABI only the class and the text come - or of the runtime): the exception of that class
 * with the message. A class without a constructor of one argument (IndexOutOfBoundsException: message, index, length; UnitMismatchException) gets the
 * message first and undefined for the rest, with its constructor of the fewest parameters; made with one argument it
 * would have no constructor at all, and its message would stay undefined (`caught: undefined`). The index and the length of an IndexOutOfBoundsException that the
 * runtime's indexError wrote into the text ("Array index 7 out of range (length 3).") are read back from it: the native build has them (makeIndexError). */
Value makeClassError(const char* cls, Value message) {
    Vm* vm = g_vmCur;
    VmClass* c = vm ? vmClassNamed(vm->prog, vmName(vm->prog, cls)) : NULL;
    if (c && !vmFindCtor(vm, c, 1, &message)) {
        Value args[16];
        int32_t arity = 0, i;
        uint32_t k;
        if (strcmp(cls, "IndexOutOfBoundsException") == 0) {
            char text[200];
            const char* at;
            long long index, length;
            strToUtf8(message, text, sizeof text);
            at = strstr(text, " out of range (length ");
            if (at) {
                while (at > text && at[-1] != ' ') at--;
                if (sscanf(at, "%lld out of range (length %lld).", &index, &length) == 2) return makeIndexError(message, (int64_t)index, (int64_t)length);
            }
        }
        for (k = 0; k < c->nctors; k++) if (c->ctors[k].arity > 1 && c->ctors[k].arity <= 16 && (arity == 0 || c->ctors[k].arity < arity)) arity = c->ctors[k].arity;
        for (k = 0; k < c->nxctors; k++) {
            int32_t n = (int32_t)c->xctors[k]->nparams;
            if (n > 1 && n <= 16 && (arity == 0 || n < arity)) arity = n;
        }
        if (arity > 1) {
            args[0] = message;
            for (i = 1; i < arity; i++) args[i] = Undef();
            return vmMakeException(cls, arity, args);
        }
    }
    return vmMakeException(cls, 1, &message);
}
const char* g_dimNames[FIRE_NDIMS] = {""};

/* The catch block of a handler of the VM: runs on top of the throw site (the runtime's throwValue calls it), on a pseudo frame of the function that owns
 * the try, until it leaves (the unwinding state says where to). */
static void vmCatchFn(void* ctx, uint32_t ci, Value e) {
    VmHandlerRec* rec = (VmHandlerRec*)ctx;
    Vm* vm = rec->vm;
    VmFrame* owner = &vm->frames[rec->frame];
    VmFrame* f;
    VmScope* s;
    int32_t base;
    if (vm->nframes >= VM_FRAMES) fire_crash("Stack overflow: the VM ran out of frames for a catch block.");
    vm->copyMask = 0;   /* (the exception of a call that did not start: its CopyArgs are not for the first call of the catch block) */
    rec->token = g_pending ? g_pending->token : 0;
    rec->inCatch = true;
    rec->deferred = NULL;
    rec->exitChunk = NULL;
    rec->exitIp = NULL;
    s = scNew(vm, rec->scope);
    scDefine(s, e);
    excCatch(e, &s->own);   /* (the exception belongs to the scope of its handler: it dies when the handler is left - SPEC 2.1) */
    f = &vm->frames[vm->nframes++];
    f->chunk = owner->chunk;
    f->ip = owner->chunk->code + rec->t->addrs[ci];
    f->scope = s;
    f->base = s;
    f->self = owner->self;
    f->proto = owner->proto;
    f->ctargs = owner->ctargs;
    f->spBase = vm->sp;
    f->kind = FR_CATCH;
    f->catchEnded = 0;
    f->retMode = RM_PUSH;
    f->after = Undef();
    f->rec = rec;
    f->frzInit = NULL;
    f->nfin = vm->nfin;
    f->nheld = 0;
    f->holdTo = NULL;
    f->accBase = owner->accBase;   /* (a `return` in the catch is the owner's) */
    base = vm->nframes - 1;
    vmRun(vm, base);
}

/* The handler at the bottom of a script: an exception that nothing catches. The text of the VM's command line (UncaughtScriptException) - then the
 * script ends: its frames are unwound and everything it owns is destroyed as at the normal end, destructors included (SPEC 7.6; a native build does the same). */
static void vmUnhandledFn(void* ctx, uint32_t ci, Value e) {
    Vm* vm = (Vm*)ctx;
    bool first = vm->failed == 0 && !vm->ending;   /* (the exception that fails the script: reported to the host and on the error output. One that a destructor throws while everything is destroyed - at the normal end, or after an exception - is dropped: SPEC 7.6) */
    bool atTheEnd = !first || vm->ending;
    (void)ci;
    if (FIRE_UNLIKELY(g_dbgArmed) && vmDbgUnhandled(e)) return;   /* (the debugger: stopped at the throw site; `resume` - the throw gives undefined) */
    if (first) {
        vmEmbedUnhandled(e);   /* (the exception as data for the host of libfirevm, vm_embed.c) */
        reportUnhandled(e);
        vm->failed = 1;
        g_failExit = 1;        /* (the threads' exceptions that come now are reported, not delivered: deliverThreadExceptions) */
    } else reportDroppedAtEnd(e);   /* (silent; the mode Debug says that it was dropped) */
    if (first && e.kind == K_Class && leafAlive(e)) takeGlobal(asObj(e));   /* (the first one goes with the global scope, which the end of the script destroys - last) */
    if (atTheEnd) pushHandler(&vm->bottom);   /* (the script ends; the scopes that are open and the globals are destroyed as usual, destructors included - one that throws is dropped here too) */
    exitJump(&vm->bottom, 0);
    if (!first) excDiscard(e);   /* (dropped: its destructor runs and what it owns goes, the unwinding of the destructor that threw goes on afterwards) */
}

/* ---- frozen objects (step 9 of the native backend): `==` by content, the hash of a key by content - the descriptor's callbacks get the value, so the class ---- */
static bool vmRecEq(Value a, Value b) {
    Obj* x = asObj(a);
    Obj* y = asObj(b);
    uint32_t i;
    if (x->cls != y->cls) return false;
    for (i = 0; i < x->nfields; i++) if (!frzFieldEq(objFields(x)[i], objFields(y)[i])) return false;
    return true;
}
static int64_t vmRecHash(Value a) {
    Obj* x = asObj(a);
    uint64_t h = 1469598103934665603ull ^ x->cls;
    uint32_t i;
    for (i = 0; i < x->nfields; i++) h = fire_mixHash(h * 31u + (uint64_t)keyHash(objFields(x)[i]));
    return (int64_t)h;
}

static bool vmRecCheck(Value a) {
    Vm* vm = g_vmCur;
    Obj* x = asObj(a);
    VmClass* c = vmClassOf(vm, x->cls);
    uint32_t i;
    for (i = 0; c && i < x->nfields && i < c->nlayout; i++)
        if (!frzFieldOk(objFields(x)[i])) return frozenFieldError(a, c->layout[i], objFields(x)[i]);
    return true;
}

/* The catch type of an interface (`catch (IBase e)`): its index in the VM's table of the interfaces of the program's classes. */
#define VM_IFACE_TYPE 0x40000000
static uint32_t vmIfaceIndex(Vm* vm, const char* name) {
    uint32_t i;
    if (vm->top) vm = vm->top;
    for (i = 0; i < vm->nifaces; i++) if (!strcmp(vm->ifaces[i], name)) return i;
    if ((vm->nifaces & 15) == 0) {
        vm->ifaces = (const char**)fire_realloc((void*)vm->ifaces, (vm->nifaces + 16) * sizeof(char*));
        if (!vm->ifaces) outOfMemory();
    }
    vm->ifaces[vm->nifaces] = name;
    return vm->nifaces++;
}
static int32_t vmIfaceFind(Vm* vm, const char* name) {
    uint32_t i;
    if (vm->top) vm = vm->top;
    for (i = 0; i < vm->nifaces; i++) if (!strcmp(vm->ifaces[i], name)) return (int32_t)i;
    return -1;
}

/* ---- the class descriptors: the program's classes registered at run time (like fireRegisterPlugin does for the classes of a plugin) ---- */
/* The descriptor of a class whose id is set (its row `d`), its catch types. */
static void vmDescribeClass(Vm* vm, VmClass* c, FireClassDesc* d) {
    VmProgram* p = vm->prog;
    const char* message = vmName(p, "message");
    const char* toString = vmName(p, "ToString");
    const char* exception = vmName(p, "Exception");
    VmClass* k;
    uint32_t depth = 0, t = 0;
    const char* tick;
    vmLayout(p, c);
    for (k = c; k; k = k->base) { depth++; if (k->name == exception) c->isException = true; if (k->dtor) c->hasDtor = true; }
    tick = strchr(c->name, '`');
    c->typeParams = tick ? atoi(tick + 1) : 0;
    d->name = c->name;
    d->nfields = c->nlayout;
    /* (the slot of the message: the protected field `message` behind the property `Message` of Exception - SPEC 7.1 -; a program's own class
     * Exception may hold it in an auto-property `Message` or a field `Message` instead) */
    d->messageIndex = vmFieldIndex(c, message);
    if (d->messageIndex < 0) d->messageIndex = vmFieldIndex(c, vmName(p, "_AutoMessage"));
    if (d->messageIndex < 0) d->messageIndex = vmFieldIndex(c, vmName(p, "Message"));
    /* (the time classes for the waits - fire_rt.h timeObjTicks: only the classes TimeSpan and DateTime of the package `time`, by their names, never another
     * class that merely has a field `Ticks`) */
    d->ticksIndex = -1;
    if (strcmp(c->name, "TimeSpan") == 0 || strcmp(c->name, "DateTime") == 0) d->ticksIndex = vmFieldIndex(c, vmName(p, "Ticks"));
    d->destroy = c->hasDtor ? vmDestroyObj : NULL;
    d->toString = vmHasMethodNamed(c, toString) ? vmToString : NULL;
    /* the catch types an object of the class is: every class of its chain (the catch type of class k is its id + 1; FIRE_EXC_ANY is 0) */
    {   /* (any object can be thrown and caught by its class)  */
        uint32_t ni = 0, j;
        int32_t* types;
        for (k = c; k; k = k->base) ni += k->ninterfaces;
        types = (int32_t*)fire_malloc((depth + ni + 1) * sizeof(int32_t));
        if (!types) outOfMemory();
        for (k = c; k; k = k->base) types[t++] = (int32_t)k->id + 1;
        /* (`catch (IBase e)`: an interface of the chain - its own catch type) */
        for (k = c; k; k = k->base)
            for (j = 0; j < k->ninterfaces; j++) if (k->interfaces[j]) types[t++] = VM_IFACE_TYPE + (int32_t)vmIfaceIndex(vm, k->interfaces[j]);
        types[t] = -1;
        vm->excTypes[c->id - vm->firstId] = types;
        d->excTypes = types;
    }
    d->flags = 0;
    for (k = c; k; k = k->base) if (k->flags & VC_NOCOPY) d->flags = 1;
    if (c->isException) d->flags |= 2;   /* (its text is `Class: message`, docs/spec/STACKTRACE.md) */
    if (c->flags & VC_FROZEN) { d->frzEq = vmRecEq; d->frzHash = vmRecHash; d->frzCheck = vmRecCheck; }
}
static void vmRegisterClasses(Vm* vm) {
    VmProgram* p = vm->prog;
    uint32_t base = g_classDescCount, i, n = p->nclasses;
    FireClassDesc* rows = (FireClassDesc*)fire_calloc(base + n + 1, sizeof(FireClassDesc));
    if (!rows) outOfMemory();
    if (base) memcpy(rows, g_classDescs, base * sizeof(FireClassDesc));
    vm->firstId = base;
    vm->nids = n;
    vm->byId = (VmClass**)fire_calloc(n + 1, sizeof(VmClass*));
    vm->excTypes = (int32_t**)fire_calloc(n + 1, sizeof(int32_t*));
    if (!vm->byId || !vm->excTypes) outOfMemory();
    for (i = 0; i < n; i++) { p->classes[i]->id = base + i; vm->byId[i] = p->classes[i]; }
    for (i = 0; i < n; i++) vmDescribeClass(vm, p->classes[i], &rows[base + i]);
    vm->descs = rows;
    g_classDescs = rows;
    g_enumerateItems = vmEnumerateItems;
    g_classDescCount = base + n;
}
static void vmPlGarbage(void* p);
/* More classes for the program while it runs (a fire plugin, vm_plugin.c): the next ids. The tables grow as copies - the old ones stay until the program
 * ends (another thread may be reading them). Nothing else registers classes while a program runs: its ids stay one range. */
static void vmRegisterMore(Vm* vm, VmClass** cls, uint32_t n) {
    uint32_t base = g_classDescCount, i, total = vm->nids + n;
    FireClassDesc* rows;
    VmClass** byId;
    int32_t** exc;
    if (!n) return;
    rows = (FireClassDesc*)fire_calloc(base + n + 1, sizeof(FireClassDesc));
    byId = (VmClass**)fire_calloc(total + 1, sizeof(VmClass*));
    exc = (int32_t**)fire_calloc(total + 1, sizeof(int32_t*));
    if (!rows || !byId || !exc) outOfMemory();
    memcpy(rows, g_classDescs, base * sizeof(FireClassDesc));
    memcpy(byId, vm->byId, vm->nids * sizeof(VmClass*));
    memcpy(exc, vm->excTypes, vm->nids * sizeof(int32_t*));
    for (i = 0; i < n; i++) { cls[i]->id = base + i; byId[vm->nids + i] = cls[i]; }
    vmPlGarbage(vm->byId); vmPlGarbage(vm->excTypes); vmPlGarbage(vm->descs);
    vm->byId = byId;
    vm->excTypes = exc;
    vm->nids = total;
    for (i = 0; i < n; i++) vmDescribeClass(vm, cls[i], &rows[base + i]);
    vm->descs = rows;
    g_classDescs = rows;
    g_classDescCount = base + n;
}
static void vmUnregisterClasses(Vm* vm) {
    uint32_t i;
    g_classDescCount = vm->firstId;
    g_enumerateItems = NULL;
    if (vm->firstId == 0) g_classDescs = NULL;
    else {
        /* (the rows before belong to whoever registered them before: they stay as they were) */
        FireClassDesc* keep = (FireClassDesc*)fire_malloc(vm->firstId * sizeof(FireClassDesc));
        if (!keep) outOfMemory();
        memcpy(keep, vm->descs, vm->firstId * sizeof(FireClassDesc));
        g_classDescs = keep;
    }
    for (i = 0; i < vm->nids; i++) free(vm->excTypes[i]);
    free(vm->excTypes);
    free(vm->byId);
    free((void*)vm->ifaces);
    vm->ifaces = NULL; vm->nifaces = 0;
    free(vm->descs);
    vm->descs = NULL; vm->excTypes = NULL; vm->byId = NULL; vm->nids = 0;
}
/* The catch types of a template, resolved once by the names of its classes. */
static void vmResolveHandler(Vm* vm, const VmChunk* c, VmHandlerT* t) {
    uint32_t i;
    const char* exception = vmName(vm->prog, "Exception");
    for (i = 0; i < t->ncatch; i++) {
        VmClass* c = t->types[i] ? vmClassNamed(vm->prog, t->types[i]) : NULL;
        int32_t k = c || !t->types[i] ? -1 : vmIfaceFind(vm, t->types[i]);
        t->typeIds[i] = !t->types[i] || t->types[i] == exception ? FIRE_EXC_ANY : c ? (int32_t)c->id + 1 : k >= 0 ? VM_IFACE_TYPE + k : 0x7FFFFFFF;
    }
    t->info.ncatch = t->ncatch;
    t->info.types = t->typeIds;
    t->info.hasFinally = t->finallyAddr >= 0 ? 1 : 0;
    t->info.typeMap = NULL;
    /* (the handler of a `catch expr`: LoadLocal 0 0; ClearPendingResume; ExitScope and the value - a `try` goes on with a Jump or its finally) */
    t->isExpr = t->ncatch == 1 && t->addrs[0] + 7 < c->ncode && vmPlainOp(c->code[t->addrs[0]]) == OP_LoadLocal && c->code[t->addrs[0] + 5] == OP_ClearPendingResume
        && vmPlainOp(c->code[t->addrs[0] + 6]) == OP_ExitScope && vmPlainOp(c->code[t->addrs[0] + 7]) == OP_LoadConst;
    t->resolved = true;
}

/* The conversion functions of the units (UnitConvFn has no context): a fixed pool of trampolines, each with its index into the program's classes of
 * conversion functions (docs/spec/VM_C.md: callbacks without context). */
static Value vmUnitConv(uint32_t index, bool to, Value v) {
    Vm* vm = g_vmCur;
    VmClass* c;
    VmProto* m;
    Value r;
    if (!vm || index >= vm->prog->nconv || !(c = vmClassNamed(vm->prog, vm->prog->convClasses[index]))) return v;
    m = vmFindMethod(vm, c, vmName(vm->prog, to ? "To" : "From"), 1, &v, Undef(), NULL);
    if (!m) return v;
    r = vmCallNested(vm, m, 1, &v, Undef(), FR_NESTED);
    if (g_unwind.active) return Undef();
    adopt(r, &vm->frames[vm->nframes - 1].scope->temp);
    return r;
}
#define VM_CONV(i) static Value vmUnitTo##i(Value v) { return vmUnitConv(i, true, v); } static Value vmUnitFrom##i(Value v) { return vmUnitConv(i, false, v); }
VM_CONV(0) VM_CONV(1) VM_CONV(2) VM_CONV(3) VM_CONV(4) VM_CONV(5) VM_CONV(6) VM_CONV(7)
VM_CONV(8) VM_CONV(9) VM_CONV(10) VM_CONV(11) VM_CONV(12) VM_CONV(13) VM_CONV(14) VM_CONV(15)
static const UnitConvFn g_vmUnitTo[16] = { vmUnitTo0, vmUnitTo1, vmUnitTo2, vmUnitTo3, vmUnitTo4, vmUnitTo5, vmUnitTo6, vmUnitTo7,
    vmUnitTo8, vmUnitTo9, vmUnitTo10, vmUnitTo11, vmUnitTo12, vmUnitTo13, vmUnitTo14, vmUnitTo15 };
static const UnitConvFn g_vmUnitFrom[16] = { vmUnitFrom0, vmUnitFrom1, vmUnitFrom2, vmUnitFrom3, vmUnitFrom4, vmUnitFrom5, vmUnitFrom6, vmUnitFrom7,
    vmUnitFrom8, vmUnitFrom9, vmUnitFrom10, vmUnitFrom11, vmUnitFrom12, vmUnitFrom13, vmUnitFrom14, vmUnitFrom15 };

/* ---- the units of the program: its table becomes the runtime's (unitsInit), its symbols the ones a text may name (g_textUnits) ---- */
static TextUnit* g_vmTextUnits;
/* The rows of the table whose display text is lent (the program's, a plugin's, a constant: the rows the VM makes) - the others the runtime made with a text of
 * their own (unitMul, unitDiv, unitInternText, the root: malloc'ed), which goes with the table. */
static uint8_t* g_vmUnitLent;
static uint32_t g_vmUnitLentCap;
static void vmUnitsLent(uint32_t from) {
    uint32_t i;
    if (g_udCount > g_vmUnitLentCap) {
        uint32_t cap = g_udCount + 64;
        uint8_t* grown = (uint8_t*)fire_realloc(g_vmUnitLent, cap);
        if (!grown) outOfMemory();
        memset(grown + g_vmUnitLentCap, 0, cap - g_vmUnitLentCap);
        g_vmUnitLent = grown; g_vmUnitLentCap = cap;
    }
    for (i = from; i < g_udCount; i++) g_vmUnitLent[i] = 1;
}
static void vmInstallUnits(Vm* vm) {
    VmProgram* p = vm->prog;
    static const char* const builtins[] = { "m", "g", "s", "b", "B", "l", "min", "h", "d" };
    static const char* const bases[] = { "m", "g", "s", "b", "b", "m", "s", "s", "s" };
    static const int exps[] = { 1, 1, 1, 1, 1, 3, 1, 1, 1 };
    static const double scales[] = { 1.0, 1.0, 1.0, 1.0, 8.0, 0.001, 60.0, 3600.0, 86400.0 };
    static const bool prefixable[] = { true, true, true, true, true, true, false, false, false };
    uint32_t i, rows = p->unitRows, nt = 0;
    for (i = 0; i < FIRE_NDIMS; i++) g_dimNames[i] = i < p->ndims ? p->dimNames[i] : "";
    unitsInit(p->unitInit, rows, g_vmUnitTo, g_vmUnitFrom);
    g_vmTextUnits = (TextUnit*)fire_calloc(16, sizeof(TextUnit));
    for (i = 0; i < 9; i++) {
        int32_t dims[FIRE_NDIMS];
        uint32_t d;
        memset(dims, 0, sizeof dims);
        for (d = 0; d < FIRE_NDIMS && g_dimNames[d][0] && strcmp(g_dimNames[d], bases[i]) != 0; d++) { }
        if (d >= FIRE_NDIMS) continue;
        if (!g_dimNames[d][0]) { g_dimNames[d] = bases[i]; if (d >= p->ndims) p->ndims = d + 1; }
        dims[d] = exps[i];
        g_vmTextUnits[nt].symbol = builtins[i];
        g_vmTextUnits[nt].unit = unitIntern(dims, scales[i], builtins[i]);
        g_vmTextUnits[nt].prefixable = prefixable[i];
        nt++;
    }
    {   /* the units of the program (`unit in = 2.54cm`): by their symbol and their name */
        uint32_t k;
        TextUnit* more = (TextUnit*)fire_realloc(g_vmTextUnits, (nt + 2 * p->ncustomUnits + 1) * sizeof(TextUnit));
        if (!more) outOfMemory();
        g_vmTextUnits = more;
        for (k = 0; k < p->ncustomUnits; k++) {
            struct VmCustomUnit* cu = &p->customUnits[k];
            uint32_t u = 0, r;
            for (r = 1; r < rows && !u; r++) if (p->unitInit[r].display && !strcmp(p->unitInit[r].display, cu->symbol)) u = r;   /* (the row of the file: with its offset and conversion functions) */
            if (!u) u = cu->offset != 0.0 ? unitAppend(cu->dims, cu->scale, cu->symbol, cu->offset, -1, -1) : unitIntern(cu->dims, cu->scale, cu->symbol);
            g_vmTextUnits[nt].symbol = cu->symbol; g_vmTextUnits[nt].unit = u; g_vmTextUnits[nt].prefixable = cu->prefixed; nt++;
            if (strcmp(cu->name, cu->symbol) != 0) { g_vmTextUnits[nt].symbol = cu->name; g_vmTextUnits[nt].unit = u; g_vmTextUnits[nt].prefixable = false; nt++; }
        }
    }
    g_textUnits = g_vmTextUnits;
    g_textUnitCount = nt;
    vmUnitsLent(0);
}
/* The end of the program: the runtime's table of units goes (unitsInit made it - the names are malloc'ed, the symbols are the program's), with the
 * dimensions a plugin added; the next program installs its own. */
static void vmUninstallUnits(void) {
    uint32_t i;
    for (i = 0; i < g_udCount; i++) {
        free((void*)g_ud[i].name);
        if (g_ud[i].display && (i >= g_vmUnitLentCap || !g_vmUnitLent[i])) free((void*)g_ud[i].display);
    }
    free(g_ud);
    free(g_vmUnitLent); g_vmUnitLent = NULL; g_vmUnitLentCap = 0;
    g_ud = NULL; g_udCount = g_udCap = 0;
    for (i = 0; i < FIRE_NDIMS; i++) g_dimNames[i] = "";
    g_dimsAdded = false;
    g_textUnits = NULL; g_textUnitCount = 0;
    free(g_vmTextUnits); g_vmTextUnits = NULL;
}

/* The unit a declaration demands (`int x : mm`, CheckUnit, a field's requiredUnit): Unit.Parse of the text - "§"-coded units of the program, the units a
 * text may name, else a word of its own as a new base dimension (`apples`). The result is kept per text (the texts are interned or constants). */
struct VmDemand { const char* text; uint32_t unit; bool any, toFloat, dimensionOnly; Value display; struct VmDemand* next; };
static VmDemand* g_vmDemands;
static uint32_t vmUnitOfName(Vm* vm, const char* text) {
    fire_char16 buf[128];
    uint32_t n = (uint32_t)utf8ToUtf16(text, buf, 128), u;
    if (!text[0] || !strcmp(text, "unitless")) return 0;
    if ((unsigned char)text[0] == 0xC2 && (unsigned char)text[1] == 0xA7) {   /* "§symbol§dims§scale§offset§conv§ulconv" */
        char tmp[256], *parts[8];
        int np = 0;
        int32_t dims[FIRE_NDIMS];
        char* q;
        snprintf(tmp, sizeof tmp, "%s", text);
        for (q = tmp; *q && np < 8;) {
            if ((unsigned char)q[0] == 0xC2 && (unsigned char)q[1] == 0xA7) { *q = 0; q += 2; parts[np++] = q; } else q++;
        }
        memset(dims, 0, sizeof dims);
        if (np >= 4) {
            char* e = parts[1];
            while (*e) {
                char* comma = strchr(e, ',');
                char* colon;
                if (comma) *comma = 0;
                colon = strrchr(e, ':');
                if (colon) {
                    uint32_t d;
                    const char* sym;
                    *colon = 0;
                    sym = vmName(vm->prog, e);
                    for (d = 0; d < FIRE_NDIMS && g_dimNames[d][0] && strcmp(g_dimNames[d], sym) != 0; d++) { }
                    if (d < FIRE_NDIMS) { if (!g_dimNames[d][0]) g_dimNames[d] = sym; dims[d] = atoi(colon + 1); }
                }
                if (!comma) break;
                e = comma + 1;
            }
            {   /* (with an offset or conversion functions: the row of that unit - the file's when it has one) */
                const char* sym = vmName(vm->prog, parts[0]);
                double scale = atof(parts[2]), offset = np > 3 ? atof(parts[3]) : 0.0;
                int32_t conv[2] = { -1, -1 };
                int q;
                uint32_t r;
                for (q = 0; q < 2; q++) {
                    const char* cn = np > 4 + q && parts[4 + q][0] ? vmName(vm->prog, parts[4 + q]) : NULL;
                    uint32_t c;
                    if (!cn) continue;
                    for (c = 0; c < vm->prog->nconv && vm->prog->convClasses[c] != cn; c++) { }
                    if (c == vm->prog->nconv && c < 16) vm->prog->convClasses[vm->prog->nconv++] = cn;
                    if (c < 16) conv[q] = (int32_t)c;
                }
                uint32_t before = g_udCount;
                if (offset == 0.0 && conv[0] < 0 && conv[1] < 0) { u = unitIntern(dims, scale, sym); vmUnitsLent(before); return u; }
                for (r = 1; r < g_udCount; r++)
                    if (g_ud[r].display && !strcmp(g_ud[r].display, sym) && g_ud[r].offset == offset && g_ud[r].scale == scale) return r;
                u = unitAppend(dims, scale, sym, offset, conv[0], conv[1]);
                vmUnitsLent(before);
                return u;
            }
        }
        return 0;
    }
    if (unitOfText(buf, n, &u)) return u;
    {   /* a word of its own: a base dimension of its own */
        int32_t dims[FIRE_NDIMS];
        uint32_t d;
        const char* sym = vmName(vm->prog, text);
        memset(dims, 0, sizeof dims);
        for (d = 0; d < FIRE_NDIMS && g_dimNames[d][0] && strcmp(g_dimNames[d], sym) != 0; d++) { }
        if (d >= FIRE_NDIMS) return 0;
        if (!g_dimNames[d][0]) g_dimNames[d] = sym;
        dims[d] = 1;
        {
            uint32_t before = g_udCount;
            u = unitIntern(dims, 1.0, sym);
            vmUnitsLent(before);
            return u;
        }
    }
}
static VmDemand* vmDemand(Vm* vm, const char* text) {
    VmDemand* d;
    const char* t = text;
    for (d = g_vmDemands; d; d = d->next) if (d->text == text) return d;
    d = (VmDemand*)vmAlloc(&vm->prog->arena, sizeof(VmDemand));
    d->text = text;
    if (*t == '#') { d->toFloat = true; t++; }
    if (!strcmp(t, "any")) d->any = true;
    else {
        char shown[256];
        if (!strncmp(t, "any ", 4)) { d->dimensionOnly = true; t += 4; }
        d->unit = vmUnitOfName(vm, t);
        if ((unsigned char)t[0] == 0xC2 && (unsigned char)t[1] == 0xA7) {
            const char* e = t + 2;
            const char* end = strstr(e, "\xC2\xA7");
            size_t len = end ? (size_t)(end - e) : strlen(e);
            snprintf(shown, sizeof shown, "%s%.*s", d->dimensionOnly ? "any " : "", (int)len, e);
        } else snprintf(shown, sizeof shown, "%s%s", d->dimensionOnly ? "any " : "", t);
        d->display = vmConstStrUtf8(vm->prog, shown);
    }
    d->next = g_vmDemands;
    g_vmDemands = d;
    return d;
}
/* (the unit of a number for the overload parameter with this demand: ovUnitPenalty) */
static int vmOvUnit(Vm* vm, Value v, const char* demand) {
    VmDemand* d = vmDemand(vm, demand);
    return ovUnitPenalty(v, d->any ? 3 : d->dimensionOnly ? 2 : 1, d->unit);
}
/* the demand with the text of a unit of the run time (VM memory's, unitSuffix): the text of a derived unit need not be readable again */
static void vmDemandOfUnit(Vm* vm, const char* text, uint32_t unit) {
    VmDemand* d;
    for (d = g_vmDemands; d; d = d->next) if (d->text == text) return;
    d = (VmDemand*)vmAlloc(&vm->prog->arena, sizeof(VmDemand));
    d->text = text; d->unit = unit;
    d->display = vmConstStrUtf8(vm->prog, text);
    d->next = g_vmDemands;
    g_vmDemands = d;
}
/* Value.AdaptToUnit (CheckUnit, a field or parameter with a unit): converted into the unit of the demand, or the exception. */
static Value vmAdaptUnit(Vm* vm, Value v, const char* text) {
    VmDemand* d = vmDemand(vm, text);
    if (d->any) return d->toFloat ? intToFloat(v) : v;
    if (v.unit == d->unit && (v.kind == K_Float || (!d->toFloat && v.kind == K_Int))) return v;
    return adaptUnit(v, d->unit, d->dimensionOnly, d->toFloat, d->display);
}

/* ---- type arguments (SetTypeArgs, TypeParamIsOf, `__type_arg`): the runtime's interned TArgs, each TArg one of the VM (its display text; the VM
 * checks with its own functions: these callbacks have no context, and the VM cannot make one per type) ---- */
static const TArg* vmTArgNamed(Vm* vm, const char* text) {
    VmTArg* t;
    for (t = vm->top->targs; t; t = t->next) if (t->text == text) return &t->ta;
    t = (VmTArg*)vmAlloc(&vm->prog->arena, sizeof(VmTArg));
    t->text = text;
    t->ta.display = text;
    if (text[0] == '!') {   /* ("!int": `defined int`) */
        t->ta.plain = vmTArgNamed(vm, vmIntern(vm->prog, text + 1, strlen(text + 1)));
        text++;
    }
    t->ta.isFloat = !strcmp(text, "float");
    t->ta.kind = !strcmp(text, "int") ? K_Int : !strcmp(text, "float") ? K_Float : !strcmp(text, "bool") ? K_Bool : !strcmp(text, "string") ? K_String
        : !strcmp(text, "char") ? K_Char : K_Undefined;
    t->cls = vmClassNamed(vm->prog, vmName(vm->prog, text));
    t->next = vm->top->targs;
    vm->top->targs = t;
    return &t->ta;
}
/* The k-th type argument of a list, NULL: not known - also one behind the end of the list (a call through `any` can name fewer than the method has). Every
 * list of the VM is one internTArgsN made: its length stands in front of it. */
static const TArg* vmTArgAt(TArgs ta, uint32_t k) { return ta && k < internedTArgsLen(ta) ? ta[k] : NULL; }
/* ... its text; NULL: not known */
static const char* vmTArgTextAt(TArgs ta, uint32_t k) { const TArg* t = vmTArgAt(ta, k); return t && t->display && t->display[0] ? t->display : NULL; }

/* ... a number into an array without a type, `text` the type argument of the parameter ("int:cm"): of exactly the unit it demands (the text read last is kept) */
static bool vmRawAddUnit(Vm* vm, VmProto* p, const char* text, Value v) {
    TNum num;
    const char* t = text[0] == '!' ? text + 1 : text;
    if ((v.kind != K_Int && v.kind != K_Float) || v.reserved != 0 || v.wide != 0 || v.unit == 0) return false;
    if (p->rawArg != text) {
        p->rawNum = 0;
        p->rawArg = text;
        if (targNumParse(t, strlen(t), &num) && num.demand && num.bits == 0) {
            char demand[200];
            VmDemand* d;
            snprintf(demand, sizeof demand, "%s%s", num.isFloat ? "#" : "", num.demand);
            d = vmDemand(vm, vmName(vm->prog, demand));
            if (!d->any && !d->dimensionOnly) { p->rawNum = num.isFloat ? K_Float : K_Int; p->rawUnit = d->unit; }
        }
    }
    return p->rawNum != 0 && p->rawNum == v.kind && p->rawUnit == v.unit;
}
/* `[RawAdd]` (SPEC 8.5): the call of a method that begins with RawAdd. True: the runtime has put the argument behind the last element (rawAddTyped: a value without an
 * owner that fits) and counted up - the call is over, its result (undefined) lies in the place of the arguments. False: nothing has happened, the method runs. */
static bool vmRawAdd(Vm* vm, VmProto* p, int drop, Value self) {
    Value* top = vm->stack + vm->sp - 1;
    Value v = *top, a;
    Value* count;
    Obj* o;
    Arr* arr;
    if (!rawAddOwnerless(v.kind) || self.kind != K_Class || !leafAlive(self)) return false;
    if (vm->pendingArgNames != NULL || vm->holdNext != NULL || vm->ovError != 0 || vm->pendingTArgsFor == 1) return false;
    o = asObj(self);
    /* (an actor; an object with a probed field; a thread at an object of the globals, in a section too: the method) */
    if ((o->h.flags & (2 | 8)) || (g_isThread && sharedValue(self))) return false;
    if (FIRE_UNLIKELY(!(p->aside & 4))) {   /* (the first time: the slots, by the class that declares the method) */
        const uint8_t* at = p->chunk->code + 1;
        VmClass* c = p->declaring ? p->declaring : p->owner;
        int32_t items = c ? vmFieldIndex(c, p->chunk->kname[at[0] | (at[1] << 8)]) : -1, n = c ? vmFieldIndex(c, p->chunk->kname[at[2] | (at[3] << 8)]) : -1;
        if (items < 0 || n < 0 || items > 0xFFFF || n > 0xFFFF || (c->flags & VC_FROZEN)) { p->aside &= (uint8_t)~2; return false; }
        p->rawAt[0] = (uint16_t)items;
        p->rawAt[1] = (uint16_t)n;
        p->aside |= 4;
    }
    a = objFields(o)[p->rawAt[0]];
    count = &objFields(o)[p->rawAt[1]];
    if (count->kind != K_Int || !rawAddFree(a, count->i)) return false;
    arr = arrOf(a);
    {
        uint8_t k = p->chunk->code[5];
        const TArg* t = NULL;
        TArg read;
        if (k < 0xFE) {
            VmClass* c = p->declaring ? p->declaring : p->owner;
            if (o->cls == c->id) t = vmTArgAt(objTArgs(o), k);   /* (as nearly always: an object of the class that declares the method) */
            else {
                const char* text = vmTypeArgOf(vm, self, c->name, k);
                if (text) { memset(&read, 0, sizeof read); read.display = text; if (text[0] == '!') read.plain = &read; t = &read; }
            }
            if (t && (!t->display || !t->display[0] || strcmp(t->display, "any") == 0)) t = NULL;
        }
        if (arr->typed) { if (!rawAddTyped(arr, (FireLen)count->i, v, t)) return false; }
        else {
            if (k == 0xFE || (t && !vmRawAddUnit(vm, p, t->display, v))) return false;
            rawAddValue(arr, (FireLen)count->i, v);
        }
    }
    count->i++;
    vm->copyMask = 0;
    vm->pendingExplicit = 0;
    vm->sp -= (uint32_t)(1 + drop);
    vm->stack[vm->sp++] = Undef();
    return true;
}

static const TArg* vmTArgOfToken(Vm* vm, VmFrame* fr, const Value* sp, const char* s, size_t len);
static const char* vmTTextSubst(Vm* vm, const char* t, size_t len, const char* const* args, uint32_t nargs);
/* A text of SetTypeArgs with type parameters in it, nested (`List<$0@Box>`, DECISIONS Nachtrag 19.12.2026 (3)): each resolved, the text with them. */
static const TArg* vmTArgOfNested(Vm* vm, VmFrame* fr, const Value* sp, const char* s, size_t len) {
    const char* args[16];
    char re[1024];
    size_t pos = 0, i;
    uint32_t m = 0;
    const char* r;
    for (i = 0; i < len && pos + 8 < sizeof re; ) {
        size_t tl = 0;
        const TArg* ta;
        if (s[i] != '$') { re[pos++] = s[i++]; continue; }
        while (i + tl < len && s[i + tl] != ',' && s[i + tl] != '>' && s[i + tl] != '<') tl++;
        ta = m < 16 ? vmTArgOfToken(vm, fr, sp, s + i, tl) : NULL;
        if (m < 16) args[m] = ta && ta->display && ta->display[0] ? ta->display : NULL;
        pos += (size_t)snprintf(re + pos, sizeof re - pos, "$%u", m);
        m++;
        i += tl;
    }
    r = vmTTextSubst(vm, re, pos, args, m < 16 ? m : 16);
    return r ? vmTArgNamed(vm, r) : NULL;
}
/* (sp: the top of the stack where the arguments of a call lie, for the texts that take a unit from one of them - NULL: no call) */
static TArgs vmTArgsOf(Vm* vm, VmFrame* fr, const Value* sp, const char* text) {
    const TArg* items[64];
    uint32_t n = 0;
    const char* s = text;
    if (!text || !*text) return NULL;
    /* (one entry per type parameter, NULL for one that is not known here - the last one too, "Dog|": the guards read the entry of their type parameter) */
    for (;;) {
        const char* e = strchr(s, '|');
        size_t len = e ? (size_t)(e - s) : strlen(s);
        const TArg* ta = NULL;
        if (len && s[0] != '$' && memchr(s, '$', len)) ta = vmTArgOfNested(vm, fr, sp, s, len);
        else if (len && s[0] == '$') ta = vmTArgOfToken(vm, fr, sp, s, len);
        else if (len) ta = vmTArgNamed(vm, vmIntern(vm->prog, s, len));
        if (n == sizeof items / sizeof items[0]) return NULL;   /* (more than any program has: none is known) */
        items[n++] = ta;
        if (!e) break;
        s = e + 1;
    }
    return internTArgsN(items, n);
}
static const char* vmTArgOfValues(Vm* vm, const Value* sp, const char* s, size_t len);
/* one `$k@Class` / `$k@` of a text of SetTypeArgs, or one `$=int=1` */
static const TArg* vmTArgOfToken(Vm* vm, VmFrame* fr, const Value* sp, const char* s, size_t len) {
    const TArg* ta = NULL;
    if (len > 2 && s[1] == '=') {   /* `$=int=1;2/0:List`: a number with the unit an argument has */
        const char* text = vmTArgOfValues(vm, sp, s + 2, len - 2);
        return vmTArgNamed(vm, text);
    }
    {
        {
            int k = atoi(s + 1);
            const char* at = (const char*)memchr(s, '@', len);
            if (at && (size_t)(at - s) + 1 == len) ta = vmTArgAt(fr->ctargs, (uint32_t)k);   /* `$k@`: of the call */
            else if (fr->self.kind == K_Class && leafAlive(fr->self)) {   /* `$k@Class`: of `this` - through the type arguments its class gives its base
                                                                          classes when the code is inherited (`class Ints : List<int>`: `new ListIter<T>` in List's code is a ListIter<int>, as natively) */
                VmClass* own = vmClassOfValue(vm, fr->self);
                char cls[160], plain[160];
                size_t cn = at ? len - (size_t)(at - s) - 1 : 0;
                if (cn >= sizeof cls) cn = sizeof cls - 1;
                memcpy(cls, at ? at + 1 : "", cn); cls[cn] = 0;
                if (!own || !cn || !strcmp(own->name, cls) || !strcmp(vmPlainName(own->name, plain, sizeof plain), cls)) {
                    ta = vmTArgAt(objTArgs(asObj(fr->self)), (uint32_t)k);
                } else { const char* t = vmTypeArgOf(vm, fr->self, cls, k); if (t) ta = vmTArgNamed(vm, vmIntern(vm->prog, t, strlen(t))); }
            } else if ((fr->self.kind == K_Array || fr->self.kind == K_Buffer) && at && len - (size_t)(at - s) - 1 == 6 && memcmp(at + 1, "$array", 6) == 0) {
                /* (`$0@$array`: the element type of the array the method of `class extends T[]` runs on) */
                const char* t = vmTypeArgOf(vm, fr->self, "$array", k);
                if (t) ta = vmTArgNamed(vm, vmIntern(vm->prog, t, strlen(t)));
            }
        }
    }
    return ta;
}
/* Is the type `name` (a type argument's text) `target` or one that derives from it or implements it? */
static bool vmTypeTextIsOf(Vm* vm, const char* name, const char* target) {
    char a[160], b[160];
    const char* lt;
    VmClass* c;
    size_t n;
    char* t;
    lt = strchr(name, '<'); n = lt ? (size_t)(lt - name) : strlen(name); if (n >= sizeof a) n = sizeof a - 1; memcpy(a, name, n); a[n] = 0;
    lt = strchr(target, '<'); n = lt ? (size_t)(lt - target) : strlen(target); if (n >= sizeof b) n = sizeof b - 1; memcpy(b, target, n); b[n] = 0;
    t = strchr(a, '`'); if (t) *t = 0;
    t = strchr(b, '`'); if (t) *t = 0;
    if (!strcmp(a, b)) return true;
    c = vmClassNamed(vm->prog, vmName(vm->prog, a));
    if (!c) {
        uint32_t i;
        for (i = 0; i < vm->prog->nclasses && !c; i++) { char p[160]; if (!strcmp(vmPlainName(vm->prog->classes[i]->name, p, sizeof p), a)) c = vm->prog->classes[i]; }
    }
    for (; c; c = c->base) {
        char p[160];
        uint32_t i;
        if (!strcmp(vmPlainName(c->name, p, sizeof p), b)) return true;
        for (i = 0; i < c->ninterfaces; i++) if (c->interfaces[i] && !strcmp(vmPlainName(c->interfaces[i], p, sizeof p), b)) return true;
    }
    return false;
}
