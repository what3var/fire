/* fire VM in C: the event handlers of windows as members of the main program's group (docs/ROADMAP_TASKS.md step 5c; natively: fire_rt.h fire_groupCall) - a
 * handler that waits (`Sleep`, `await`, a channel) stops only itself: the loop that called it goes on, the window stays responsive, and the handler goes on at a
 * later wait of the main program or at the loop's switch point (fire_host.group_run: every Tick). Only one handler or the main program runs at a time, and
 * only where one waits does another get its turn.
 *
 * A handler runs on the main program's thread - windows belong to a thread - but on a C stack of its own (fire_coro.h), since the wait may be deep in the calls
 * of the interpreter and the runtime. Until it waits for the first time it is an ordinary nested call: its frames and values lie above those of the main
 * program in the same Vm, traces and the debugger see both. When it waits, its part of the Vm (frames, operand stack, finally records) is put aside, and
 * before it goes on again the part that lies there by then is: a frame is named by its index, so each part must be back in its place while it runs
 * (Vm.low: where the part of the one that runs begins). The state of the strand (FIRE_THREAD_VARS) is saved and loaded with it.
 *
 * A handler that a native called back from inside another native call of its own (a modal loop in a handler) does not give the thread away: the library is in the
 * middle of a call. It waits like the main program does, serving the windows; the other handlers go on meanwhile. */
#ifdef FIRE_VM_GROUP
#define VM_MEMBER_STACK (8u * 1024u * 1024u)   /* (reserved; what is used is committed - like a system thread's) */
#define VM_MEMBERS_SPARE 4u

/* What belongs to the code that runs, not to the program, in a Vm: saved and loaded with a switch. */
#define VM_EXEC(X) \
    X(uint32_t, sp) X(int32_t, nframes) X(int32_t, low) X(Value, ret) X(Value, callGives) X(bool, callFails) X(uint64_t, copyMask) X(OwnList*, holdNext) \
    X(TArgs, pendingTArgs) X(uint8_t, pendingTArgsFor) X(uint8_t, pendingExplicit) X(uint32_t, pendingTArgsN) X(const char*, pendingArgNames) \
    X(uint8_t, ovError) X(const char*, ovErrorName) X(struct VmProto*, ovErrorFor) X(const char*, pendingExact) X(bool, initNext) X(VmHandlerRec*, dead) \
    X(VmHandlerRec*, stepped) X(jmp_buf*, exitJump) X(int32_t, frameLimit) X(uint32_t, spLimit) X(uint8_t, traceSkip) X(uint32_t, nfin) X(uint8_t, awaitNext)
typedef struct VmExec {
#define X(type, name) type name;
    VM_EXEC(X)
#undef X
} VmExec;

/* One side of a switch: the state of its code, and the part of the Vm it has put aside. */
typedef struct VmSide {
    FireStrandVars vars;
    VmExec exec;
#ifndef FIRE_TLS_STRUCT
    const char* castElem; const char* paramElem; const FireFnInfo* pkgNat;
    int pkgDepth, pkgBarrier, sbHitCap, nnats;
    VmTraceNat nats[VM_TRACE_NATS];
#endif
    char* part;             /* (frames, values, finally records, the debugger's marks - one block) */
    size_t capPart;
    bool aside;
} VmSide;

typedef struct VmGuest {
    fire_coro* coro;
    fire_coro* back;            /* who gave it the thread */
    struct VmGuest* outer;     /* ... which member that is (NULL: the main program) */
    VmSide own, under;          /* its state while it waits; the state of `outer` while it runs */
    int32_t frame0; uint32_t sp0, fin0;   /* where its part of the Vm begins */
    bool sync, done, split;     /* its first turn: the event still waits for it; it ended; it waited once */
    bool failed, left, fatal;
    Value exc;
    Value lam, args[16];
    int argc;
    Pool pool; AccState acc; Zombies zombies;   /* (the buffers of its strand: the next handler takes them over) */
    uint64_t seen; int64_t wake;   /* what it waits for: an event after `seen`, the time `wake` (0: none) */
    struct VmGuest* next;      /* in the list of those that wait, or of the spare ones */
} VmGuest;

static VmGuest* g_vmMember = NULL;        /* the handler that runs (NULL: the main program) */
static VmGuest* g_vmWaiting = NULL;
static VmGuest* g_vmSpare = NULL;
static uint32_t g_vmSpareN = 0;

static void vmSideSave(VmSide* s, Vm* vm) {
    fire_strandSave(&s->vars);
#define X(type, name) s->exec.name = vm->name;
    VM_EXEC(X)
#undef X
#ifndef FIRE_TLS_STRUCT
    s->castElem = g_vmCastElem; s->paramElem = g_vmParamElem; s->pkgNat = g_vmPkgNat;
    s->pkgDepth = g_vmPkgDepth; s->pkgBarrier = g_vmPkgBarrier; s->sbHitCap = g_vmSbHitCap; s->nnats = g_vmTraceNnats;
    memcpy(s->nats, g_vmTraceNats, sizeof s->nats);
#endif
}
static void vmSideLoad(const VmSide* s, Vm* vm) {
    fire_strandLoad(&s->vars);
#define X(type, name) vm->name = s->exec.name;
    VM_EXEC(X)
#undef X
#ifndef FIRE_TLS_STRUCT
    g_vmCastElem = s->castElem; g_vmParamElem = s->paramElem; g_vmPkgNat = s->pkgNat;
    g_vmPkgDepth = s->pkgDepth; g_vmPkgBarrier = s->pkgBarrier; g_vmSbHitCap = s->sbHitCap; g_vmTraceNnats = s->nnats;
    memcpy(g_vmTraceNats, s->nats, sizeof s->nats);
#endif
    if (vm->dbg) vm->dbg->chainN = -1;
}
/* Copies what of `s` (saved: its counts) lies above the beginning of the part of `m` out of the Vm, or back into it. */
static void vmSidePart(VmSide* s, const VmGuest* m, Vm* vm, bool out) {
    size_t nf = s->exec.nframes > m->frame0 ? (size_t)(s->exec.nframes - m->frame0) : 0;
    size_t nv = s->exec.sp > m->sp0 ? (size_t)(s->exec.sp - m->sp0) : 0;
    size_t nn = s->exec.nfin > m->fin0 ? (size_t)(s->exec.nfin - m->fin0) : 0;
    struct { void* at; size_t n; } p[8];
    size_t total = 0;
    int i, np = 0;
#define PART(address, count) do { p[np].at = (void*)(address); p[np].n = (count); total += (p[np].n + 15u) & ~(size_t)15u; np++; } while (0)
    PART(vm->frames + m->frame0, nf * sizeof(VmFrame));
    PART(vm->stack + m->sp0, nv * sizeof(Value));
    PART(vm->fin + m->fin0, nn * sizeof(VmFinally));
    if (vm->dbg) {
        PART(vm->dbg->hidden + m->frame0, nf);
        PART(vm->dbg->opAt + m->frame0, nf * sizeof(uint16_t));
        PART(vm->dbg->keyProto + m->frame0, nf * sizeof(void*));
        PART(vm->dbg->keyBase + m->frame0, nf * sizeof(void*));
        PART(vm->dbg->keyKind + m->frame0, nf);
    }
#undef PART
    if (out && total > s->capPart) {
        s->part = (char*)fire_realloc(s->part, total);
        if (!s->part) outOfMemory();
        s->capPart = total;
    }
    for (i = 0, total = 0; i < np; i++) {
        if (p[i].n && out) memcpy(s->part + total, p[i].at, p[i].n);
        else if (p[i].n) memcpy(p[i].at, s->part + total, p[i].n);
        total += (p[i].n + 15u) & ~(size_t)15u;
    }
    s->aside = out;
}

/* Gives the thread to `m` until it waits or ends. */
static void vmMemberRun(VmGuest* m, Vm* vm) {
    m->outer = g_vmMember;
    m->back = m->outer ? m->outer->coro : fire_coro_self();
    if (!m->back) outOfMemory();
    vmSideSave(&m->under, vm);
    if (m->split) {
        vmSidePart(&m->under, m, vm, true);
        vmSidePart(&m->own, m, vm, false);
        vmSideLoad(&m->own, vm);
    }
    g_vmMember = m;
    fire_coro_switch(m->back, m->coro);
    g_vmMember = m->outer;
    if (m->under.aside) vmSidePart(&m->under, m, vm, false);
    vmSideLoad(&m->under, vm);
    if (m->fatal) {
        /* (a run-time error of the runtime in it ends the program: as if it had happened here) */
        fire_vmExit(vm->exitCode);
    }
}
/* The member that runs gives the thread back. */
static void vmMemberAway(VmGuest* m, Vm* vm) {
    if (!m->done && !m->split) {
        /* (from now on its frames are its own: a trace of it ends at the handler) */
        int i;
        m->split = true;
        vm->low = m->frame0;
        for (i = 0; i < VM_TRACE_NATS; i++) if (g_vmTraceNats[i].frame <= m->frame0) g_vmTraceNats[i].frame = -1;
    }
    vmSideSave(&m->own, vm);
    if (!m->done) vmSidePart(&m->own, m, vm, true);
    fire_coro_switch(m->coro, m->back);
}

/* The handler: as fire_rt.h groupCallMain. */
static void vmMemberCall(VmGuest* m, Vm* vm) {
    jmp_buf jb;
    vm->exitJump = &jb;
    if (setjmp(jb) == 0) {
        OwnList scratch;
        int i;
        ownListInit(&scratch, poolMark(), NULL);
        for (i = 0; i < m->argc; i++) adopt(m->args[i], &scratch);   /* (what came with the event: its own now) */
        fire_cbCall(m->lam, m->argc, m->args, &scratch);
        if (m->sync && g_unwind.active) {
            /* (it ended before it waited: its exception goes to the native that called it, `leave` to the main program - as with a callback that is no member) */
            if (g_unwind.kind == UW_DEFER) { m->exc = g_unwind.value; m->failed = true; }
            else m->left = true;
            clearUnwind();
        }
        fire_cbReport();
        if (g_unwind.active) clearUnwind();
        leave(&scratch);
        release(m->lam);
        vmFreeDead(vm, m->frame0);
        vmFreeStepped(vm, m->frame0);
    } else m->fatal = true;
}
static void vmMemberMain(void* p) {
    VmGuest* m = (VmGuest*)p;
    for (;;) {   /* (a spare one is given the next handler) */
        vmMemberCall(m, g_vmMain);
        m->pool = g_pool; m->acc = g_acc; m->zombies = g_zombies;
        m->done = true;
        vmMemberAway(m, g_vmMain);
    }
}
static void vmMemberFree(VmGuest* m) {
    if (m->done) { free(m->pool.items); free(m->acc.items); free(m->zombies.more); }   /* (one that was given up is in the middle of something) */
    free(m->own.part);
    free(m->under.part);
    fire_coro_free(m->coro);
    free(m);
}
static void vmMemberEnded(VmGuest* m) {
    fire_atomic_add(&g_groupLive, (uint32_t)-1);
    if (g_vmSpareN < VM_MEMBERS_SPARE) { m->next = g_vmSpare; g_vmSpare = m; g_vmSpareN++; }
    else vmMemberFree(m);
    notifyEvent();   /* (the end of the program waits for the handlers) */
}

static bool vmGroupLive(void) { return fire_atomic_load(&g_groupLive) != 0; }
static bool vmGroupFree(void) { return g_vmMember == NULL && g_vmCur == g_vmMain && g_vmMain != NULL && !g_isThread && !g_vmMain->ending; }
static void vmGroupCall(Value lam, int argc, const Value* args) {
    Vm* vm = g_vmMain;
    VmGuest* m = g_vmSpare;
    FireStrandVars fresh;
    int i;
    if (m) { g_vmSpare = m->next; g_vmSpareN--; }
    else {
        m = (VmGuest*)fire_calloc(1, sizeof(VmGuest));
        if (!m) outOfMemory();
        m->coro = fire_coro_new(vmMemberMain, m, VM_MEMBER_STACK);
        if (!m->coro) outOfMemory();
    }
    m->next = NULL;
    m->sync = true; m->done = false; m->split = false;
    m->failed = false; m->left = false; m->fatal = false;
    m->frame0 = vm->nframes; m->sp0 = vm->sp; m->fin0 = vm->nfin;
    m->lam = lam;
    retain(lam);
    m->argc = argc < 16 ? argc : 16;
    for (i = 0; i < m->argc; i++) {
        Owned* o = ownedOf(args[i]);
        m->args[i] = args[i];
        if (o) { if (o->owner) ownUnlink(o); }   /* (an array of the event: it travels to the handler) */
        else retain(args[i]);
    }
    fire_atomic_add(&g_groupLive, 1);
    vmSideSave(&m->under, vm);
    m->outer = NULL;
    m->back = fire_coro_self();
    if (!m->back) outOfMemory();
    /* (its strand: the main program's role, nothing of what the main program is in the middle of; the buffers of the last handler stay) */
    fire_strandFresh(&fresh);
    {
        OwnList* const global = g_globalOwn;
        const uint32_t attn = g_attnMask;
        const int32_t quiet = g_zombies.quiet;
#ifdef FIRE_DEBUG
        DbgFrame* const dbgTop = g_dbgTop;
        const int32_t dbgNest = g_dbgNest;
        DbgThread* const dbgSelf = g_dbgSelf;
#endif
#ifdef FIRE_TLS_STRUCT
        const VmTls tls = g_vmTls;
#endif
        fire_strandLoad(&fresh);
        g_globalOwn = global;
        g_attnMask = attn;
        g_pool.items = m->pool.items; g_pool.cap = m->pool.cap; g_pool.kept = m->pool.kept;
        g_acc.items = m->acc.items; g_acc.cap = m->acc.cap;
        g_zombies.more = m->zombies.more; g_zombies.capLeaves = m->zombies.capLeaves; g_zombies.quiet = quiet;
#ifdef FIRE_DEBUG
        g_dbgTop = dbgTop; g_dbgNest = dbgNest; g_dbgSelf = dbgSelf;
#endif
#ifdef FIRE_TLS_STRUCT
        g_vmTls = tls;
#endif
    }
    g_vmPkgNat = NULL; g_vmPkgDepth = 0; g_vmPkgBarrier = 0;
    fire_stackGuardSet(m->coro->base ? m->coro->stackLow : NULL, m->coro->base ? m->coro->stackSize : 0);
    vm->dead = NULL; vm->stepped = NULL;
    g_vmMember = m;
    fire_coro_switch(m->back, m->coro);
    g_vmMember = NULL;
    vmSideLoad(&m->under, vm);
    m->sync = false;
    if (m->fatal) fire_vmExit(vm->exitCode);
    if (!m->done) {
        VmGuest** at = &g_vmWaiting;
        while (*at) at = &(*at)->next;
        *at = m;
        return;
    }
    if (m->failed) fire_cbDefer(m->exc);
    else if (m->left) startLeave();
    vmMemberEnded(m);
}

bool fire_vmGroupWait(uint64_t seen, int64_t wake) {
    VmGuest* m = g_vmMember;
    if (!m || g_vmPkgDepth > 0) return false;   /* (inside a native of its own: see above) */
    m->seen = seen;
    m->wake = wake;
    vmMemberAway(m, g_vmMain);
    return true;
}
static bool vmMemberReady(const VmGuest* m) {
    bool news;
    if (m->wake && steadyMs() >= m->wake) return true;
    fire_mutex_lock(&g_evM);
    news = g_evCount != m->seen;
    fire_mutex_unlock(&g_evM);
    return news;
}
bool fire_vmGroupRun(int64_t* next) {
    VmGuest* turn;
    VmGuest** at;
    bool ran = false;
    *next = 0;
    if (!g_vmWaiting || g_isThread || g_vmCur != g_vmMain || g_unwind.active || g_vmPkgDeferredSet) return false;
    turn = g_vmWaiting;   /* (each that waits now once: what one of them starts or wakes has its turn at the next switch point) */
    g_vmWaiting = NULL;
    while (turn) {
        VmGuest* m = turn;
        turn = m->next;
        m->next = NULL;
        if (!g_unwind.active && vmMemberReady(m)) {
            ran = true;
            vmMemberRun(m, g_vmMain);
            if (m->done) { vmMemberEnded(m); continue; }
        }
        for (at = &g_vmWaiting; *at; at = &(*at)->next) {}
        *at = m;
        if (m->wake && (!*next || m->wake < *next)) *next = m->wake;
    }
    return ran;
}
/* The end of the script: none waits any more (the end of the main program waited for them) - unless a fatal error ended it; those are given up. */
static void vmGroupEnd(void) {
    g_vmMember = NULL;
    while (g_vmWaiting) { VmGuest* m = g_vmWaiting; g_vmWaiting = m->next; vmMemberFree(m); }
    while (g_vmSpare) { VmGuest* m = g_vmSpare; g_vmSpare = m->next; vmMemberFree(m); }
    g_vmSpareN = 0;
    fire_atomic_store(&g_groupLive, 0);
    fire_coro_selfRelease();
}
#else
static bool vmGroupFree(void) { return false; }
static bool vmGroupLive(void) { return false; }
static void vmGroupCall(Value lam, int argc, const Value* args) { (void)lam; (void)argc; (void)args; }
static void vmGroupEnd(void) {}
#endif
