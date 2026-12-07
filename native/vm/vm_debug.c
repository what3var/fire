/* fire VM in C: the debugger (docs/ROADMAP_C_PORT.md phase B step 6, docs/spec/VM_C.md "Debugger"). The VM speaks the debug protocol of native programs
 * (docs/spec/NATIVE_DEBUG_PROTOCOL.md) with the agent of the runtime (native/runtime/fire_debug.h, FIRE_DEBUG_AGENT): its transports (tcp, stdio framed),
 * its thread, its commands, its values, `set`, the profiler - spark's NativeDebugTarget drives a program of the VM like a native one.
 *
 * What the agent reads is the shadow stack of a native debug build (DbgFrame: function, variables by level, `this`, position). The generated code keeps it
 * all the time; the VM makes it only when a thread stops (vmDbgPark): the logical frames of the C# VM from the VM's frames, each with its scope chain (one
 * DbgLevel per scope, the names of the slots from the DeclareLocal that made them - Scope.DebugNameOf), `this`, the position. While a thread runs, its
 * g_dbgTop is one frame with the position only (what an `unhandled` stop of the runtime's own - a fire thread - shows).
 *
 * The decisions are those of the C# VM's stepping loops (VM.StepLine/StepInto/StepOut/RunUntilBreakpoint), taken before every instruction while a debugger
 * is attached (the hook in vmRun): the position is that of the instruction (Chunk.GetLocation), the depth that of the C# VM's frames. What the C# VM runs
 * nested (getters, setters, operators, GetIndex/SetIndex, destructors, ToString, default values, lambdas a native calls, the constructor of an exception the
 * runtime makes) is hidden: a frame that an instruction other than a call made (or one run nested - FR_NESTED). A catch block (FR_CATCH, run on top of the
 * throw site) is the frame of its function; the frames of the throw site under it are gone for the debugger. */

#define VM_DBG_HIDDEN 1
#define VM_DBG_LAZY 0x80   /* (DbgFrame.hidden of a frame the VM made for the agent: its levels are made when it is read - vmDbgReady) */

/* A frame for the agent (its DbgFrame first: the agent's pointer is the frame's) and what it is made from. */
typedef struct VmDbgFrame {
    DbgFrame f;
    DbgFunc fn;
    Vm* vm;
    int32_t vmi, own;        /* the VM's frame (for a catch block: the frame of its scope and ip) and the frame of its function */
    uint32_t j;              /* 0: the innermost */
    uint8_t bottom, ready;
    DbgLevel* levels; uint32_t capLevels;
    DbgVar* vars; Value** slots; uint32_t capVars;
} VmDbgFrame;
static uint64_t g_vmDbgReadied;   /* frames made ready since the start (the tests measure the laziness: FIRE_DEBUG_STATS) */

typedef struct VmDbg {
    DbgFrame cur;            /* g_dbgTop while the strand runs: the position of the innermost visible frame (no function, no variables) */
    uint8_t* hidden;         /* per frame index: run nested (VM_FRAMES) */
    uint16_t* opAt;          /* per frame index: the instruction it runs (seen at its last hook) - what made the frame above it */
    const void** keyProto;   /* per frame index: the frame the marks are for (its function and its scope: a frame that replaced it is looked at anew) */
    const void** keyBase;
    uint8_t* keyKind;
    VmScope* declScope;      /* a DeclareLocal ran: the scope, the slot it made, its name (written into the scope at the next instruction) */
    uint32_t declSlot;
    const char* declName;
    /* the chain of visible frames, computed when the frames change */
    int32_t chainN;
    const void* chainKey;
    int chainHidden;
    uint32_t chainDepth;
    /* the position: the range of code where it holds */
    const VmChunk* rangeChunk;
    uint32_t rangeStart, rangeEnd;
    int32_t posSrc, posLine;
    /* the frames as the agent reads them while the strand stands (vmDbgMaterialize) */
    VmDbgFrame* frames; uint32_t capFrames, nframes;
    uint64_t made;           /* (how often the chain was made) */
} VmDbg;

static DbgProgram g_vmDbgProg;
static DbgSource* g_vmDbgSources;
static DbgGlobal* g_vmDbgGlobals;
static uint32_t g_vmDbgGlobalsCap;
static int32_t* g_vmDbgLines;
static Vm* g_vmDbgMain;          /* the program under the debugger (the first one of the process) */
static int g_vmDbgStarted;
static DbgClass* g_vmDbgClasses;  /* by class id - firstId (fire_dbgClass) */
static uint32_t g_vmDbgClassCount;
static Value g_vmDbgUndef;      /* (undefined: what a slot the scope does not have shows) */
static DbgGlobal* g_vmDbgStatics;      /* the static fields of the classes for `evaluate` (made for g_vmDbgStaticClasses classes) */
static uint32_t g_vmDbgStaticClasses;

/* The location of an offset (Chunk.GetLocationRange): source and line, and the range of offsets where it holds. */
static void vmDbgLocation(const VmChunk* c, uint32_t off, int32_t* src, int32_t* line, uint32_t* start, uint32_t* end) {
    int32_t lo = 0, hi = (int32_t)c->nlines - 1, found = -1;
    while (lo <= hi) {
        int32_t mid = (lo + hi) >> 1;
        if ((uint32_t)c->lines[3 * mid] <= off) { found = mid; lo = mid + 1; }
        else hi = mid - 1;
    }
    if (start) *start = found < 0 ? 0 : (uint32_t)c->lines[3 * found];
    if (end) *end = found + 1 < (int32_t)c->nlines ? (uint32_t)c->lines[3 * (found + 1)] : 0xFFFFFFFFu;
    *src = found < 0 ? 0 : c->lines[3 * found + 1];
    *line = found < 0 ? 0 : c->lines[3 * found + 2];
}

static VmDbg* vmDbgOf(Vm* vm) {
    VmDbg* d = vm->dbg;
    if (d) return d;
    d = (VmDbg*)fire_calloc(1, sizeof(VmDbg));
    if (!d) outOfMemory();
    d->hidden = (uint8_t*)fire_calloc(VM_FRAMES, 1);
    d->opAt = (uint16_t*)fire_calloc(VM_FRAMES, sizeof(uint16_t));
    d->keyProto = (const void**)fire_calloc(VM_FRAMES, sizeof(void*));
    d->keyBase = (const void**)fire_calloc(VM_FRAMES, sizeof(void*));
    d->keyKind = (uint8_t*)fire_calloc(VM_FRAMES, 1);
    if (!d->hidden || !d->opAt || !d->keyProto || !d->keyBase || !d->keyKind) outOfMemory();
    d->chainN = -1;
    d->cur.lv = -1;
    vm->dbg = d;
    return d;
}

static void vmDbgFree(Vm* vm) {
    VmDbg* d = vm->dbg;
    if (!d) return;
    if (g_dbgTop == &d->cur || (d->frames && (void*)g_dbgTop >= (void*)d->frames && (void*)g_dbgTop < (void*)(d->frames + d->capFrames))) g_dbgTop = NULL;
    if (d->frames) { uint32_t i; for (i = 0; i < d->capFrames; i++) { free(d->frames[i].levels); free(d->frames[i].vars); free(d->frames[i].slots); } }
    free(d->hidden); free(d->opAt); free(d->keyProto); free(d->keyBase); free(d->keyKind); free(d->frames);
    free(d);
    vm->dbg = NULL;
}

/* Is a frame that is new since the last instruction run nested? Only the calls of the bytecode make frames the C# VM steps into (`lastOp`: the instruction
 * the frame under it runs). */
static uint8_t vmDbgHiddenFrame(const VmFrame* f, uint32_t lastOp) {
    if (f->kind == FR_TOP || f->kind == FR_CATCH) return 0;
    if (f->kind == FR_NESTED) return VM_DBG_HIDDEN;
    switch (lastOp) {
        case OP_CallMethod:
            return f->kind == FR_CTOR ? VM_DBG_HIDDEN : 0;   /* (GetEnumerator of an array, a buffer, a string: the ListEnumerator the C# VM makes itself) */
        case OP_Call: case OP_CallProtoWithThis: case OP_CallBaseMethod: case OP_CallStaticMethod:
        case OP_NewObject: case OP_NewObjectOwned: case OP_ConstructBase:
            return 0;
        default: return VM_DBG_HIDDEN;
    }
}

/* The visible frames: false when the code runs nested; the depth of the C# VM (its frames without the top level). */
static bool vmDbgChain(Vm* vm, VmDbg* d) {
    int32_t n = vm->nframes, i;
    const void* key = n > 0 ? (const void*)vm->frames[n - 1].base : NULL;
    uint32_t count = 0;
    if (n == d->chainN && key == d->chainKey) return !d->chainHidden;
    d->chainN = n; d->chainKey = key;
    for (i = n - 1; i >= 0; ) {
        VmFrame* f = &vm->frames[i];
        if (f->kind == FR_CATCH) {
            if (d->hidden[f->rec->frame]) { d->chainHidden = 1; return false; }
            count++;
            i = f->rec->frame - 1;
            continue;
        }
        if (d->hidden[i]) { d->chainHidden = 1; return false; }
        count++;
        i--;
    }
    d->chainHidden = 0;
    d->chainDepth = count > 0 ? count - 1 : 0;
    return true;
}

/* The name of a slot (VM.DebugScopeChain): the DeclareLocal that made it, a parameter of the function's top level, else "(local N)". */
static const char* vmDbgSlotName(Vm* vm, VmScope* s, uint32_t slot, bool top, const VmChunk* chunk, bool global) {
    char text[40];
    if (slot < s->nnames && s->names[slot]) return s->names[slot];
    if (top && chunk && slot < chunk->nlocalNames && chunk->localNames[slot]) return chunk->localNames[slot];
    if (global) return NULL;   /* (the agent says "(global N)") */
    snprintf(text, sizeof text, "(local %u)", (unsigned)slot);
    return vmName(vm->prog, text);
}

/* The name of a function for the call stack (CppGenerator.DebugFunctionName). */
static const char* vmDbgFuncName(Vm* vm, const VmFrame* own) {
    const VmProto* p = own->proto;
    const VmClass* c;
    char text[300];
    if (own->kind == FR_TOP) return vm->isStrand ? "<fire>" : "<main>";
    if (!p) return "?";
    c = p->declaring ? p->declaring : p->owner;
    if (own->kind == FR_CTOR || own->kind == FR_BASECTOR) {
        snprintf(text, sizeof text, "%s.construct", c ? c->name : "?");
        return vmName(vm->prog, text);
    }
    if (!p->name) return "<lambda>";
    if (!c) return p->name;
    snprintf(text, sizeof text, "%s.%s", c->name, p->name);
    return vmName(vm->prog, text);
}

/* The shadow stack of a native build for the agent, made from the VM's frames while the strand stands: innermost first (g_dbgTop), its scope chain as
 * levels (innermost block first, `functionTop` where the parent is the global scope); the bottom frame of a fire thread with the level of its own globals
 * (functionTop 2).
 * Lazily: a stop (and every check of a conditional breakpoint) makes only the chain - each frame's link, depth, `this` and the position of the innermost
 * one. The function name, the position and the levels of a frame are made when the agent first reads that frame (vmDbgReady, through DBG_READY in
 * fire_debug.h: `trace` reads them all, `scopes`/`evaluate` only their frame), so a stop in a deep recursion costs the frames that are asked for. */
static void vmDbgReadyFrame(VmDbgFrame* x);
static DbgFrame* vmDbgMaterialize(Vm* vm, VmDbg* d) {
    int32_t i;
    uint32_t count = 0, j;
    for (i = vm->nframes - 1; i >= 0; count++) i = vm->frames[i].kind == FR_CATCH ? vm->frames[i].rec->frame - 1 : i - 1;
    if (count == 0) return NULL;
    if (count > d->capFrames) {
        uint32_t cap = d->capFrames ? d->capFrames : 16;
        while (cap < count) cap *= 2;
        d->frames = (VmDbgFrame*)fire_realloc(d->frames, cap * sizeof(VmDbgFrame));
        if (!d->frames) outOfMemory();
        memset(d->frames + d->capFrames, 0, (cap - d->capFrames) * sizeof(VmDbgFrame));
        d->capFrames = cap;
    }
    d->nframes = count;
    d->made++;
    for (i = vm->nframes - 1, j = 0; i >= 0; j++) {
        VmFrame* f = &vm->frames[i];
        VmDbgFrame* x = &d->frames[j];
        DbgFrame* df = &x->f;
        x->vm = vm;
        x->vmi = i;
        x->own = f->kind == FR_CATCH ? f->rec->frame : i;
        x->j = j;
        x->bottom = j + 1 == count;
        x->ready = 0;
        x->fn.name = NULL;
        x->fn.levels = NULL;
        df->fn = &x->fn;
        df->vars = NULL;
        df->lv = -1;
        df->thisSlot = &f->self;
        df->src = 0; df->line = 0;
        df->depth = count - 1 - j;
        df->hidden = VM_DBG_LAZY;
        df->prev = j + 1 < count ? &d->frames[j + 1].f : NULL;
        i = f->kind == FR_CATCH ? f->rec->frame - 1 : i - 1;
    }
    {
        /* (the innermost frame's position: the stop reports it) */
        VmFrame* f = &vm->frames[d->frames[0].vmi];
        uint32_t off = (uint32_t)(f->ip - f->chunk->code);
        if (f->ip >= f->chunk->code && off <= f->chunk->ncode && f->chunk->lines) vmDbgLocation(f->chunk, off, &d->frames[0].f.src, &d->frames[0].f.line, NULL, NULL);
    }
    return &d->frames[0].f;
}

/* Room for the levels and the variables of one frame. */
static void vmDbgFrameRoom(VmDbgFrame* x, uint32_t levels, uint32_t vars) {
    if (levels > x->capLevels) {
        uint32_t cap = x->capLevels ? x->capLevels : 4;
        while (cap < levels) cap *= 2;
        x->levels = (DbgLevel*)fire_realloc(x->levels, cap * sizeof(DbgLevel));
        if (!x->levels) outOfMemory();
        x->capLevels = cap;
    }
    if (vars > x->capVars) {
        uint32_t cap = x->capVars ? x->capVars : 8;
        while (cap < vars) cap *= 2;
        x->vars = (DbgVar*)fire_realloc(x->vars, cap * sizeof(DbgVar));
        x->slots = (Value**)fire_realloc(x->slots, cap * sizeof(Value*));
        if (!x->vars || !x->slots) outOfMemory();
        x->capVars = cap;
    }
}

/* A frame is read for the first time since the stop: its function name, its position, its scope chain (and at the bottom of a fire thread the level of
 * its own globals). */
static void vmDbgReadyFrame(VmDbgFrame* x) {
    Vm* vm = x->vm;
    VmFrame* f = &vm->frames[x->vmi];
    VmFrame* own = &vm->frames[x->own];
    DbgFrame* df = &x->f;
    uint32_t off = (uint32_t)(f->ip - f->chunk->code), nlev = 0, nvar = 0, k;
    int32_t nl = 0;
    VmScope* s;
    if (x->ready) return;
    x->ready = 1;
    if (x->j > 0 && f->ip >= f->chunk->code && off <= f->chunk->ncode && f->chunk->lines) vmDbgLocation(f->chunk, off == 0 ? off : off - 1, &df->src, &df->line, NULL, NULL);
    x->fn.name = vmDbgFuncName(vm, own);
    for (s = f->scope; s && s != vm->global; s = s->parent) { nlev++; nvar += s->n; }
    if (vm->isStrand && x->bottom) { nlev++; nvar += vm->global->n > vm->sharedCount ? vm->global->n - vm->sharedCount : 0; }
    vmDbgFrameRoom(x, nlev + 1, nvar + 1);
    nvar = 0;
    for (s = f->scope; s && s != vm->global && nvar + s->n < 0xFFF0u; s = s->parent) {   /* (a DbgVar's index is 16 bits) */
        DbgLevel* lv = &x->levels[nl];
        bool top = s->parent == vm->global;
        lv->parent = -1;
        lv->functionTop = top ? 1 : 0;
        lv->count = (uint16_t)s->n;
        lv->vars = &x->vars[nvar];
        for (k = 0; k < s->n; k++) {
            x->vars[nvar].name = vmDbgSlotName(vm, s, k, top, f->chunk, false);
            x->vars[nvar].index = (uint16_t)nvar;
            x->slots[nvar] = k < s->hi ? &s->slots[k] : (Value*)&g_vmDbgUndef;
            nvar++;
        }
        if (nl > 0) x->levels[nl - 1].parent = nl;
        nl++;
    }
    df->lv = nl > 0 ? 0 : -1;
    if (vm->isStrand && x->bottom) {
        /* the level of the fire thread's own globals ends the chain of its bottom frame */
        DbgLevel* lv = &x->levels[nl];
        VmScope* g = vm->global;
        lv->parent = -1;
        lv->functionTop = 2;
        lv->count = (uint16_t)(g->n > vm->sharedCount ? g->n - vm->sharedCount : 0);
        lv->vars = &x->vars[nvar];
        for (k = vm->sharedCount; k < g->n; k++) {
            x->vars[nvar].name = vmDbgSlotName(vm, g, k, false, NULL, false);
            x->vars[nvar].index = (uint16_t)nvar;
            x->slots[nvar] = k < g->hi ? &g->slots[k] : (Value*)&g_vmDbgUndef;
            nvar++;
        }
        if (nl > 0) x->levels[nl - 1].parent = nl;
        else df->lv = nl;
        nl++;
    }
    x->fn.levels = nl > 0 ? x->levels : NULL;
    df->vars = nl > 0 ? (Value* const*)x->slots : NULL;
    g_vmDbgReadied++;
}

/* (DBG_READY of fire_debug.h: a frame the VM made lazily is about to be read) */
static void vmDbgReady(DbgFrame* f) {
    if (f && f->hidden == VM_DBG_LAZY) vmDbgReadyFrame((VmDbgFrame*)f);
}

/* The globals of the program for the agent (VM.DebugGlobals: the slots declared so far, with the names of their declarations). Under the GIL. */
static void vmDbgGlobals(void) {
    VmScope* g;
    uint32_t i;
    if (!g_vmDbgMain) return;
    g = g_vmDbgMain->global;
    if (g->n > g_vmDbgGlobalsCap) {
        uint32_t cap = g_vmDbgGlobalsCap ? g_vmDbgGlobalsCap : 64;
        while (cap < g->n) cap *= 2;
        g_vmDbgGlobals = (DbgGlobal*)fire_realloc(g_vmDbgGlobals, cap * sizeof(DbgGlobal));
        if (!g_vmDbgGlobals) outOfMemory();
        g_vmDbgGlobalsCap = cap;
    }
    for (i = 0; i < g->n; i++) {
        g_vmDbgGlobals[i].name = vmDbgSlotName(g_vmDbgMain, g, i, false, NULL, true);
        g_vmDbgGlobals[i].slot = i < g->hi ? &g->slots[i] : NULL;
    }
    g_vmDbgProg.globals = g_vmDbgGlobals;
    g_vmDbgProg.nglobals = (int32_t)g->n;
    g_dbgGlobalCount = (int32_t)g->n;
    if (g_vmDbgMain->prog->nclasses != g_vmDbgStaticClasses) {
        /* the static fields ("Class.field": the names of `evaluate`), made again when a plugin brought classes */
        VmProgram* p = g_vmDbgMain->prog;
        uint32_t n = 0, k;
        for (i = 0; i < p->nclasses; i++) n += p->classes[i]->nstatic;
        free(g_vmDbgStatics);
        g_vmDbgStatics = (DbgGlobal*)fire_calloc(n + 1, sizeof(DbgGlobal));
        if (!g_vmDbgStatics) outOfMemory();
        n = 0;
        for (i = 0; i < p->nclasses; i++) {
            VmClass* c = p->classes[i];
            for (k = 0; k < c->nstatic; k++) {
                char text[300];
                snprintf(text, sizeof text, "%s.%s", c->name, c->snames[k]);
                g_vmDbgStatics[n].name = vmName(p, text);
                g_vmDbgStatics[n].slot = &c->svals[k];
                n++;
            }
        }
        g_vmDbgProg.statics = g_vmDbgStatics;
        g_vmDbgProg.nstatics = (int32_t)n;
        g_vmDbgStaticClasses = p->nclasses;
    }
}

/* The thread stops (the agent's dbgPark) with the frames made for the agent. */
static void vmDbgPark(Vm* vm, VmDbg* d, DbgThread* t, const char* reason) {
    DbgFrame* top = vmDbgMaterialize(vm, d);
    vmDbgGlobals();
    g_dbgTop = top ? top : &d->cur;
    dbgPark(t, reason, 1);
    g_dbgTop = &d->cur;
    d->chainN = -1;   /* (a `set` may have run code: the frames are looked at again) */
}

/* The runtime is about to throw an exception it made (vmMakeException): until the next instruction, g_dbgTop is the strand's frames - a fire thread that
 * the runtime's agent stops at it (fire_dbgUnhandled: nothing of the thread catches it) shows its call stack and its scopes. */
static void vmDbgSnapshot(Vm* vm) {
    VmDbg* d;
    DbgFrame* top;
    if (!g_dbgSelf || g_dbgNest || vm->nframes <= 0) return;
    d = vmDbgOf(vm);
    d->chainN = -1;
    if (!vmDbgChain(vm, d)) return;
    top = vmDbgMaterialize(vm, d);
    {
        /* (made at once: the runtime may unwind the frames before its agent reads them) */
        uint32_t j;
        for (j = 0; j < d->nframes; j++) vmDbgReadyFrame(&d->frames[j]);
    }
    vmDbgGlobals();
    if (top) g_dbgTop = top;
}

/* Would a catch block take the exception (VM.WouldBeCaught) - the bottom of the script does not count? */
static void vmUnhandledFn(void* ctx, uint32_t ci, Value e);
static bool vmDbgWouldBeCaught(Value exception) {
    Handler* h;
    uint32_t i;
    for (h = g_handlers; h; h = h->prev) {
        if (h->finallyOnly || h->fn == vmUnhandledFn) continue;
        for (i = 0; i < h->info->ncatch; i++)
            if (h->info->types[i] < 0 || excMatches(exception, FIRE_HANDLER_TYPE(h->info, i))) return true;
    }
    return false;
}

/* An exception that nothing catches: the thread stops at the throw site (fire_dbgUnhandled). True: the debugger ignores it (`resume`). */
static bool vmDbgStopUnhandled(Vm* vm, VmDbg* d, DbgThread* t, Value exception) {
    bool resumed;
    if (exception.p == t->declined) return false;
    t->exc = exception; t->hasExc = 1; t->resumeExc = 0;
    vmDbgPark(vm, d, t, "unhandled");
    resumed = t->resumeExc != 0;
    t->hasExc = 0; t->resumeExc = 0;
    if (!resumed) t->declined = exception.p;
    return resumed;
}

/* The hook before every instruction while a debugger is attached (vmRun): the names of declared slots, the frames that are run nested, the profiler,
 * breakpoints, steps, pause, an unhandled `throw`. The frame's ip and the stack are synced; the strand may stand here (the GIL released). */
static FIRE_COLD void vmDbgStep(Vm* vm) {
    VmDbg* d = vmDbgOf(vm);
    DbgThread* t = g_dbgSelf;
    VmFrame* fr = &vm->frames[vm->nframes - 1];
    VmChunk* c = fr->chunk;
    uint32_t off, op;
    int32_t k;
    const char* reason = NULL;
    if (d->declScope) {
        /* (the slot the DeclareLocal made gets its name: Scope.SetDebugName) */
        VmScope* s = d->declScope;
        d->declScope = NULL;
        if (s->n > d->declSlot) {
            if (d->declSlot >= s->capNames) {
                uint32_t cap = s->capNames ? s->capNames * 2 : 8;
                while (cap <= d->declSlot) cap *= 2;
                s->names = (const char**)fire_realloc(s->names, cap * sizeof(char*));
                if (!s->names) outOfMemory();
                s->capNames = cap;
            }
            while (s->nnames < d->declSlot) s->names[s->nnames++] = NULL;
            s->names[d->declSlot] = d->declName;
            if (s->nnames <= d->declSlot) s->nnames = d->declSlot + 1;
        }
    }
    /* the frames that are new (from the top down to the first one already seen): run nested unless a call of the frame under them made them */
    for (k = vm->nframes - 1; k >= 0; k--) {
        VmFrame* f = &vm->frames[k];
        if (d->keyProto[k] == (const void*)f->proto && d->keyBase[k] == (const void*)f->base && d->keyKind[k] == f->kind) break;
        d->keyProto[k] = f->proto; d->keyBase[k] = f->base; d->keyKind[k] = f->kind;
        d->hidden[k] = vmDbgHiddenFrame(f, k > 0 ? d->opAt[k - 1] : 0xFFFFu);
        d->chainN = -1;
    }
    if (fr->ip < c->code || fr->ip >= c->code + c->ncode) { d->opAt[vm->nframes - 1] = 0xFFFFu; return; }   /* (the stub of an unwinding) */
    off = (uint32_t)(fr->ip - c->code);
    op = *fr->ip;
    if (t && !g_dbgNest && vmDbgChain(vm, d)) {
        int32_t src, line;
        uint32_t depth = d->chainDepth;
        g_dbgTop = &d->cur;   /* (not a snapshot of vmDbgSnapshot any more) */
        if (c != d->rangeChunk || off < d->rangeStart || off >= d->rangeEnd) {
            if (c->lines) vmDbgLocation(c, off, &d->posSrc, &d->posLine, &d->rangeStart, &d->rangeEnd);
            else { d->posSrc = 0; d->posLine = 0; d->rangeStart = 0; d->rangeEnd = 0xFFFFFFFFu; }
            d->rangeChunk = c;
        }
        src = d->posSrc; line = d->posLine;
        d->cur.src = src; d->cur.line = line; d->cur.depth = depth;
        if (g_dbgProfile && (src != t->profSrc || line != t->profLine)) dbgProfHit(t, src, line, off == d->rangeStart);
        if (t->pauseReq) reason = "pause";
        else switch (t->mode) {
            case DBG_RUN:
                if (t->fresh || src != t->lastSrc || line != t->lastLine) {
                    int fresh = t->fresh;
                    t->fresh = 0;
                    t->lastSrc = src; t->lastLine = line;
                    if (!fresh) {
                        DbgBp* bp = dbgBreakpointAt(src, line);
                        if (bp && DBG_BP_PLAIN(bp)) reason = "breakpoint";
                        else if (bp) {
                            /* (a condition, a hit count, a message: asked here, on the strand, with the frames made for the agent) */
                            DbgFrame* top = vmDbgMaterialize(vm, d);
                            vmDbgGlobals();
                            g_dbgTop = top ? top : &d->cur;
                            if (dbgBreakpointHit(t, bp)) reason = "breakpoint";
                            g_dbgTop = &d->cur;
                        }
                    }
                }
                break;
            case DBG_INTO: if (line != t->startLine || depth != t->startDepth) reason = "step"; break;
            case DBG_OVER: if (depth <= t->startDepth && line != t->startLine) reason = "step"; break;
            case DBG_OUT: if (depth < t->startDepth) reason = "step"; break;
            default: break;
        }
        if (reason) vmDbgPark(vm, d, t, reason);
        if (op == OP_Throw && g_dbgArmed && vm->sp > 0) {
            /* `throw` of an exception that nothing will catch: the thread stops before anything is unwound (also past a finally, VM.PauseOnUnhandled);
             * `resume` ignores it - the throw gives undefined */
            Value x = vm->stack[vm->sp - 1];
            if (x.kind == K_Class && leafAlive(x) && !vmDbgWouldBeCaught(x)) {
                if (vmDbgStopUnhandled(vm, d, t, x)) {
                    vm->stack[vm->sp - 1] = Undef();
                    fr->ip++;
                    op = fr->ip < c->code + c->ncode ? *fr->ip : 0xFFFFFFFFu;
                    off++;
                }
            } else if (x.kind == K_Class && leafAlive(x) && g_dbgThrown && x.p != t->thrownSeen) {
                /* a catch takes it, and the debugger asked for those too (`exceptions` with `thrown`): stop at the throw; going on, it goes to its catch
                 * (the hook sees the same throw again after the stop: it stops once) */
                t->exc = x; t->hasExc = 1; t->resumeExc = 0; t->caught = 1;
                t->thrownSeen = x.p;
                vmDbgPark(vm, d, t, "thrown");
                t->hasExc = 0; t->caught = 0;
            }
        }
    }
    d->opAt[vm->nframes - 1] = (uint16_t)op;
    if (op == OP_DeclareLocal) {
        d->declScope = fr->scope;
        d->declSlot = fr->scope->n;
        d->declName = off < c->ndeclNames ? c->declNames[off] : NULL;
    }
}

/* The bottom of the script took an exception (vmUnhandledFn, on top of the throw site): the thread stops there. True: `resume` - the throw gives undefined. */
static bool vmDbgUnhandled(Value exception) {
    Vm* vm = g_vmCur;
    VmDbg* d;
    DbgThread* t = g_dbgSelf;
    if (!vm || !t || g_dbgNest || !g_dbgArmed || exception.kind != K_Class) return false;
    d = vmDbgOf(vm);
    d->chainN = -1;
    if (!vmDbgChain(vm, d)) return false;
    if (!vmDbgStopUnhandled(vm, d, t, exception)) return false;
    if (!g_pending || !g_pending->resumable || !sameRef(g_pending->exception, exception)) return false;   /* (a rethrow: it cannot be resumed) */
    resumeThrow(exception, Undef());
    return !g_unwind.active || g_unwind.kind == UW_RESUME;
}

/* ---- what the agent asks the program (fire_debug.h: generated in a native build) ---- */
const DbgClass* fire_dbgClass(uint32_t cls) {
    Vm* vm = g_vmDbgMain;
    VmClass* c;
    if (!vm || cls < vm->firstId || cls - vm->firstId >= vm->nids) return NULL;
    if (!g_vmDbgClasses || g_vmDbgClassCount < vm->nids) {
        /* (more classes than before: a fire plugin was linked - vm_plugin.c; the rows so far are kept, the agent may hold them) */
        DbgClass* grown = (DbgClass*)fire_calloc(vm->nids + 1, sizeof(DbgClass));
        if (!grown) return NULL;
        if (g_vmDbgClasses) { memcpy(grown, g_vmDbgClasses, g_vmDbgClassCount * sizeof(DbgClass)); vmPlGarbage(g_vmDbgClasses); }
        g_vmDbgClasses = grown;
        g_vmDbgClassCount = vm->nids;
    }
    if (cls - vm->firstId >= g_vmDbgClassCount) return NULL;
    c = vm->byId[cls - vm->firstId];
    if (!c) return NULL;
    {
        DbgClass* dc = &g_vmDbgClasses[cls - vm->firstId];
        if (!dc->name) {
            /* (its chain for `is of` of `evaluate`: the class, then its bases, then the interfaces of the chain) */
            const VmClass* b;
            uint32_t n = 0, k;
            const char** isa;
            for (b = c; b; b = b->base) n += 1 + b->ninterfaces;
            isa = (const char**)fire_calloc(n + 1, sizeof(char*));
            if (isa) {
                n = 0;
                for (b = c; b; b = b->base) isa[n++] = b->name;
                for (b = c; b; b = b->base)
                    for (k = 0; k < b->ninterfaces; k++) {
                        uint32_t q;
                        bool seen = false;
                        for (q = 0; q < n; q++) if (isa[q] && b->interfaces[k] && strcmp(isa[q], b->interfaces[k]) == 0) seen = true;
                        if (!seen && b->interfaces[k]) isa[n++] = b->interfaces[k];
                    }
            }
            dc->name = c->name; dc->nfields = c->nlayout; dc->fields = c->layout; dc->places = NULL; dc->isa = (const char* const*)isa;
        }
        return dc;
    }
}
/* (the class ids the agent may ask fire_dbgClass for: `evaluate` looks a class up by its name) */
static uint32_t vmDbgClassLimit(void) { return g_vmDbgMain ? g_vmDbgMain->firstId + g_vmDbgMain->nids : 0; }
/* A fire plugin's sources got the indexes from `first` on (vm_plugin.c): the debugger hears of them (only the program under the debugger). */
static void vmDbgPluginSources(const char* plugin, int32_t first, uint32_t n, const char** files, const char** hashes) {
    if (!g_vmDbgStarted || !g_vmDbgMain || (g_vmCur && g_vmCur->top && g_vmCur->top != g_vmDbgMain)) return;
    fire_dbgVmSources(plugin, first, n, (const char* const*)files, (const char* const*)hashes);
}
/* `set` of a field: like `obj.name = value` in the program (its unit, kind, type, a record, the probes - VM.DebugAssignMember). */
void fire_dbgSetField(Value o, uint32_t index, Value x) {
    Vm* vm = g_vmCur;
    VmClass* c = vm ? vmClassOfValue(vm, o) : NULL;
    if (!c || index >= c->nlayout) { fireError("ArgumentException", "The object has no such field."); return; }
    (void)vmReflWrite(vm, NULL, o, c->layout[index], x);
}

/* ---- the start and the end ---- */
static int vmDbgLineCmp(const void* a, const void* b) {
    const int32_t* x = (const int32_t*)a;
    const int32_t* y = (const int32_t*)b;
    return x[0] != y[0] ? (x[0] < y[0] ? -1 : 1) : x[1] != y[1] ? (x[1] < y[1] ? -1 : 1) : 0;
}

/* The program starts (after its first frame is made, with the GIL): FIRE_DEBUG (or `fire --debug`) connects to the debugger, says hello and waits at the
 * entry. Only the first program of the process is debugged. */
static void vmDbgBegin(Vm* vm) {
    VmProgram* p = vm->prog;
    uint32_t i, k, n = 0, nsources;
    int32_t maxSrc = p->firstUserSource;
    if (g_vmDbgStarted || !getenv("FIRE_DEBUG")) return;
    g_vmDbgStarted = 1;
    g_vmDbgMain = vm;
    /* the lines with code (the profiler reports those that never ran too) */
    for (i = 0; i < p->nchunks; i++) n += p->chunks[i]->nlines;
    g_vmDbgLines = (int32_t*)fire_malloc((2 * (size_t)n + 2) * sizeof(int32_t));
    if (!g_vmDbgLines) outOfMemory();
    n = 0;
    for (i = 0; i < p->nchunks; i++)
        for (k = 0; k < p->chunks[i]->nlines; k++) {
            int32_t src = p->chunks[i]->lines[3 * k + 1], line = p->chunks[i]->lines[3 * k + 2];
            if (line <= 0) continue;
            if (src > maxSrc) maxSrc = src;
            g_vmDbgLines[2 * n] = src; g_vmDbgLines[2 * n + 1] = line; n++;
        }
    qsort(g_vmDbgLines, n, 2 * sizeof(int32_t), vmDbgLineCmp);
    for (i = 0, k = 0; i < n; i++)
        if (k == 0 || g_vmDbgLines[2 * i] != g_vmDbgLines[2 * (k - 1)] || g_vmDbgLines[2 * i + 1] != g_vmDbgLines[2 * (k - 1) + 1]) {
            g_vmDbgLines[2 * k] = g_vmDbgLines[2 * i]; g_vmDbgLines[2 * k + 1] = g_vmDbgLines[2 * i + 1]; k++;
        }
    g_vmDbgProg.lines = g_vmDbgLines;
    g_vmDbgProg.nlines = (int32_t)k;
    /* the sources: those the file names (a debug build), else as many as the lines name, without files */
    nsources = p->nsources ? p->nsources : (uint32_t)maxSrc + 1;
    g_vmDbgSources = (DbgSource*)fire_calloc(nsources + 1, sizeof(DbgSource));
    if (!g_vmDbgSources) outOfMemory();
    for (i = 0; i < p->nsources; i++) { g_vmDbgSources[i].file = p->sourceFiles[i]; g_vmDbgSources[i].hash = p->sourceHashes[i]; }
    g_vmDbgProg.sources = g_vmDbgSources;
    g_vmDbgProg.nsources = (int32_t)nsources;
    g_vmDbgProg.firstUser = p->firstUserSource;
    g_vmDbgProg.globals = NULL;
    g_vmDbgProg.nglobals = 0;
    g_vmDbgProg.entrySrc = 0; g_vmDbgProg.entryLine = 0;
    if (p->top->lines) vmDbgLocation(p->top, 0, &g_vmDbgProg.entrySrc, &g_vmDbgProg.entryLine, NULL, NULL);
#if defined(_WIN32)
    g_vmDbgProg.target = "windows";
#elif defined(__APPLE__)
    g_vmDbgProg.target = "macos";
#else
    g_vmDbgProg.target = "linux";
#endif
    g_vmDbgUndef = Undef();
    vmDbgOf(vm);
    /* (the runtime's agent parks the main thread at its entry as one without the GIL - a native program starts so -, but here it holds it: given back while it
     * waits, else `scopes`/`globals`/`this` at the entry - spark's panels ask for them at once - wait for it in the agent forever) */
    gilRelease();
    fire_dbgStart(&g_vmDbgProg);
    gilAcquire();
}

/* The program under the debugger has ended (everything it had is gone): `profile`, `exited`. */
static void vmDbgEnd(Vm* vm, int code) {
    if (vm != g_vmDbgMain) return;
    if (getenv("FIRE_DEBUG_STATS")) {
        /* (how lazy the frames were: the chains made at stops and checks, the frames the agent read of them) */
        VmDbg* d = vm->dbg;
        fprintf(stderr, "fire-debug-stats: chains %llu, frames read %llu\n", (unsigned long long)(d ? d->made : 0), (unsigned long long)g_vmDbgReadied);
        fflush(stderr);
    }
    fire_dbgExited(code);
    g_dbgTop = NULL;
    vmDbgFree(vm);
    g_vmDbgMain = NULL;
    free(g_vmDbgGlobals); g_vmDbgGlobals = NULL; g_vmDbgGlobalsCap = 0;
    g_vmDbgProg.globals = NULL; g_vmDbgProg.nglobals = 0; g_dbgGlobalCount = 0;
    if (g_vmDbgClasses) { uint32_t i; for (i = 0; i < g_vmDbgClassCount; i++) free((void*)g_vmDbgClasses[i].isa); }
    free(g_vmDbgClasses); g_vmDbgClasses = NULL; g_vmDbgClassCount = 0;
    free(g_vmDbgStatics); g_vmDbgStatics = NULL; g_vmDbgStaticClasses = 0;
    g_vmDbgProg.statics = NULL; g_vmDbgProg.nstatics = 0;
}
