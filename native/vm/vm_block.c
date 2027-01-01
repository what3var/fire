/* fire VM in C: blocks without a scope of their own (docs/spec/VM_C.md "Blöcke ohne eigenen Scope").
 *
 * In the bytecode every block is a scope (EnterScope ... ExitScope), because a block may own objects. Most rounds of a loop own nothing. When a function is called for the first
 * time vmFlatten looks at its blocks: a FLAT block has no VmScope. Its variables are slots of the scope around it (the operands of the instructions in it are rewritten
 * once: fewer scopes between a variable and its use), EnterScope becomes BlockIn and does next to nothing, ExitScope becomes BlockOut and lets go of the block's slots.
 *
 * Who owns what does not change. The first time a flat block really has to own something - ClaimToScope of a fresh object, `x.TakeLocal()` - it gets a VmBlock: its list, with the lists of the
 * flat blocks around it as parents; it ends with the block, in the order of the scopes it stands for. A block that never owns anything, or only looks at objects of others, never has one.
 * The temporaries of a statement are in the list of the scope: a block begins between two statements. Should any be left there from a statement before, they are put aside until the block ends.
 *
 * What keeps its scope: a block with a `try` in it, the blocks of a `try`, a `catch`, a `finally` (an unwinding goes back to a scope), the block of a `foreach` that holds its variable (its
 * collection waits on the stack, its temporaries are still needed), a block whose variable has its address taken (`ref`), a block directly in the global scope (its slots are the globals), and every block around
 * one of these. So a flat block holds flat blocks only. A function whose jumps do not fit together stays as it is.
 *
 * No change of the format, and none of the positions: an instruction keeps its place and its length. Under a debugger, and with FIRE_VM_SMALL, nothing of this happens. */

#ifdef VM_FUSED
typedef struct VmNode { int32_t parent; uint32_t level; uint16_t at, base; uint8_t real, kept; } VmNode;   /* at: the variables of the parent when it begins; base: its first slot in the scope that holds them;
                                                                                                             * kept: the address of one of its variables is taken */
typedef struct VmMark { uint16_t node, n; } VmMark;   /* the innermost block, its variables so far */
struct VmBlocks { VmNode* nodes; VmMark* marks; };   /* (a mark for every byte of the code) */
/* What a flat block owns (VmScope.blocks: the innermost first; the flat blocks around one that has it have one too). */
struct VmBlock { OwnList own; OwnList aside; struct VmBlock* next; uint32_t node; };

/* ---- looking at a function ---- */
typedef struct VmFlow { const VmChunk* c; VmNode* nodes; uint32_t nnodes, cap; uint32_t* state; uint32_t* todo; uint32_t ntodo; uint32_t* scopeAt; bool bad; } VmFlow;
#define VF_STATE(node, n) ((((uint32_t)(node) + 1) << 16) | (n))
static void vfGo(VmFlow* f, uint32_t at, uint32_t state) {
    if (at > f->c->ncode) { f->bad = true; return; }
    if (at == f->c->ncode) return;   /* (the Halt behind the end) */
    if (f->state[at] == 0) { f->state[at] = state; f->todo[f->ntodo++] = at; }
    else if (f->state[at] != state) f->bad = true;
}
static int32_t vfNode(VmFlow* f, int32_t parent, uint32_t at) {
    VmNode* n;
    if (f->nnodes >= 0xFFF0u) { f->bad = true; return 0; }
    if (f->nnodes == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 16;
        f->nodes = (VmNode*)fire_realloc(f->nodes, f->cap * sizeof(VmNode));
        if (!f->nodes) outOfMemory();
    }
    n = &f->nodes[f->nnodes];
    memset(n, 0, sizeof *n);
    n->parent = parent;
    n->level = parent < 0 ? 0 : f->nodes[parent].level + 1;
    n->at = (uint16_t)at;
    return (int32_t)f->nnodes++;
}
#define VF_U16(p) ((uint32_t)((p)[0] | ((p)[1] << 8)))
/* The variable `slot` of the block `depth` levels out: its block and the scopes in between that stay (hops); -1: no variable that is declared there. */
static int32_t vfPlace(VmFlow* f, int32_t node, uint32_t n, uint32_t depth, uint32_t slot, uint32_t* hops) {
    *hops = 0;
    while (depth-- > 0) {
        if (f->nodes[node].parent < 0) return -1;
        if (f->nodes[node].real) (*hops)++;
        n = f->nodes[node].at;
        node = f->nodes[node].parent;
    }
    if (slot >= n) return -1;
    return node;
}
/* The places a `resume` goes on at, behind the code of the chunk (forge: programfile.c, ResumeAt): `n` entries of 11 bytes, their data from the byte behind the opcode on; NULL: none */
static const uint8_t* vmResumeTable(const VmChunk* c, uint32_t* n) {
    const uint8_t* end = c->code + c->ncode - 11;
    *n = 0;
    if (c->ncode < 22 || end[0] != OP_ResumeAt || end[5] != 0xFF || end[1] || end[2] || end[3] || end[4]) return NULL;
    if (((uint32_t)VF_U16(end + 7) + 1) * 11 >= c->ncode) return NULL;
    *n = VF_U16(end + 7);
    return end - *n * 11 + 1;
}
/* Does the value that lies on the stack at `at` go to the block (ClaimToScope 0, perhaps behind a check of its type)? */
static bool vfOwns(const VmChunk* c, uint32_t at) {
    while (at < c->ncode && (c->code[at] == OP_TypeArray || c->code[at] == OP_GuardTopType || c->code[at] == OP_CheckLambdaSignature || c->code[at] == OP_CheckLambdaTypes)) at += vmOpSize(c, at);
    return at + 4 <= c->ncode && c->code[at] == OP_ClaimToScope && VF_U16(c->code + at + 1) == 0 && (c->code[at + 3] & 1);
}
/* Where a statement is over that a `resume` left (ResumeAt, kind 5): the code behind it may be there for that alone. The state is the one its statement began with.
 * false: nothing new. */
static bool vfSkips(VmFlow* f) {
    uint32_t n = 0, i, had = f->ntodo;
    const uint8_t* p = vmResumeTable(f->c, &n);
    for (i = 0; i < n; i++, p += 11) if (p[4] == 5 && VF_U16(p) < f->c->ncode && f->state[VF_U16(p)]) vfGo(f, VF_U16(p + 8), f->state[VF_U16(p)]);
    return f->ntodo > had;
}
/* `nslots`: the variables of the function when its code begins (parameters, captures); `top`: it runs in the global scope. */
static FIRE_NOINLINE void vmFlatten(VmProgram* prog, VmChunk* c, uint32_t nslots, bool top) {
    uint8_t* code = (uint8_t*)(uintptr_t)c->code;
    VmFlow f;
    uint32_t at, i, flat = 0, last;
    bool any = false;
    memset(&f, 0, sizeof f);
    f.c = c;
    for (at = 0; at < c->ncode; at += i) {   /* (a function without a block: the usual case) */
        if (code[at] == OP_EnterScope) { any = true; break; }
        if ((i = vmOpSize(c, at)) == 0) return;
    }
    if (!any || nslots > 0xFFFF) return;
    f.state = (uint32_t*)fire_calloc(c->ncode + 1, 3 * sizeof(uint32_t));
    if (!f.state) outOfMemory();
    f.todo = f.state + c->ncode + 1;
    f.scopeAt = f.todo + c->ncode + 1;   /* (an EnterScope: its block + 1) */
    vfNode(&f, -1, 0);
    f.nodes[0].real = 1;
    vfGo(&f, 0, VF_STATE(0, nslots));
    while (!f.bad && (f.ntodo > 0 || vfSkips(&f))) {
        uint32_t st, n, op, len;
        int32_t node;
        const uint8_t* p;
        at = f.todo[--f.ntodo];
        st = f.state[at];
        node = (int32_t)(st >> 16) - 1;
        n = st & 0xFFFF;
        op = code[at];
        len = vmOpSize(c, at);
        if (len == 0) { f.bad = true; break; }
        p = code + at + 1;
        switch (op) {
            case OP_EnterScope: {
                uint32_t next = at + 1 < c->ncode ? code[at + 1] : (uint32_t)OP_Halt;
                int32_t b = vfNode(&f, node, n);
                f.scopeAt[at] = (uint32_t)b + 1;
                if (next == OP_ForeachItem || next == OP_Dup || next == OP_FinallyHold || (top && node == 0)) f.nodes[b].real = 1;
                vfGo(&f, at + 1, VF_STATE(b, 0));
                break;
            }
            case OP_ExitScope:
                if (f.nodes[node].parent < 0) { f.bad = true; break; }
                vfGo(&f, at + 1, VF_STATE(f.nodes[node].parent, f.nodes[node].at));
                break;
            case OP_DeclareLocal:
                if (n >= 0xFFFE) { f.bad = true; break; }
                vfGo(&f, at + 1, VF_STATE(node, n + 1));
                break;
            case OP_Jump: vfGo(&f, VF_U16(p), st); break;
            case OP_Return: case OP_Halt: break;
            case OP_JumpIfFalse: case OP_JumpIfFalsePeek: case OP_JumpIfTruePeek: case OP_JumpIfNotLt: case OP_JumpIfNotLtEq: case OP_JumpIfNotGt: case OP_JumpIfNotGtEq: case OP_JumpIfNotEq:
            case OP_JumpIfNotNotEq: case OP_ForeachItem: case OP_PushJump:
                vfGo(&f, VF_U16(p), st);
                vfGo(&f, at + len, st);
                break;
            case OP_ForeachBegin: vfGo(&f, VF_U16(p + 6), st); vfGo(&f, at + len, st); break;
            case OP_ForeachNext: vfGo(&f, VF_U16(p), st); vfGo(&f, VF_U16(p + 2), st); vfGo(&f, at + len, st); break;
            case OP_RegisterHandler: {
                const VmHandlerT* h;
                if (VF_U16(p) >= c->nhandlers) { f.bad = true; break; }
                h = &c->handlers[VF_U16(p)];
                f.nodes[node].real = 1;
                for (i = 0; i < h->ncatch; i++) {
                    int32_t b = vfNode(&f, node, n);
                    f.nodes[b].real = 1;
                    vfGo(&f, h->addrs[i], VF_STATE(b, 1));
                }
                if (h->finallyAddr >= 0) vfGo(&f, (uint32_t)h->finallyAddr, st);
                vfGo(&f, at + len, st);
                break;
            }
            case OP_FinallyHold: case OP_UnregisterHandler: case OP_EndFinally: case OP_HoistValue: case OP_CheckWhere: case OP_RequireRefParam: case OP_GuardLocalType:
                f.nodes[node].real = 1;
                vfGo(&f, at + len, st);
                break;
            case OP_AddressOfLocal: {   /* (its slot stays where it is, also after the block) */
                int32_t b = node;
                for (i = VF_U16(p); i > 0 && b >= 0; i--) b = f.nodes[b].parent;
                if (b < 0) { f.bad = true; break; }
                f.nodes[b].kept = f.nodes[b].real = 1;
                vfGo(&f, at + len, st);
                break;
            }
            case OP_NewObject: case OP_NewArray: case OP_MakeArrayLiteral: case OP_NewJagged: case OP_MakeLambda: case OP_MakeLambdaCapturing: case OP_MakeBuffer:
                /* (`var p = new Point()`: it owns something each time - its scope is the cheaper way) */
                if (vfOwns(c, at + len)) f.nodes[node].real = 1;
                vfGo(&f, at + len, st);
                break;
            default: vfGo(&f, at + len, st); break;
        }
    }
    if (f.bad) goto done;
    /* (the block behind a RegisterHandler: what an unwinding leaves) */
    for (at = 0; at < c->ncode; at++) if (f.scopeAt[at] && at >= 3 && f.state[at - 3] && code[at - 3] == OP_RegisterHandler) f.nodes[f.scopeAt[at] - 1].real = 1;
    for (i = f.nnodes; i-- > 1;) {   /* (a block's parent has the lower number) */
        VmNode* k = &f.nodes[i];
        if (f.nodes[k->parent].kept) k->real = 1;
    }
    for (i = f.nnodes; i-- > 1;) if (f.nodes[i].real) f.nodes[f.nodes[i].parent].real = 1;
    for (i = 1; i < f.nnodes; i++) if (!f.nodes[i].real) { f.nodes[i].base = (uint16_t)(f.nodes[f.nodes[i].parent].base + f.nodes[i].at); flat++; }
    if (flat == 0) goto done;
    /* first all of it is looked at, then written */
    for (any = false;; any = true) {
        for (at = 0; at < c->ncode; at++) {
            uint8_t* p = code + at + 1;
            uint32_t op = code[at], hops;
            int32_t node = (int32_t)(f.state[at] >> 16) - 1;
            if (f.state[at] == 0) continue;
            switch (op) {
                case OP_LoadLocal: case OP_StoreLocal: case OP_StoreLocalPop: case OP_ArithLocalConstPop: case OP_AddressOfLocal: {
                    uint32_t slot = VF_U16(p + 2);
                    int32_t b = vfPlace(&f, node, f.state[at] & 0xFFFF, VF_U16(p), slot, &hops);
                    if (b < 0) goto done;
                    slot += f.nodes[b].base;
                    if (slot > 0xFFFF) goto done;
                    if (any) { p[0] = (uint8_t)hops; p[1] = (uint8_t)(hops >> 8); p[2] = (uint8_t)slot; p[3] = (uint8_t)(slot >> 8); }
                    break;
                }
                case OP_GuardLocal: {
                    uint32_t slot = VF_U16(p) + f.nodes[node].base;
                    if (slot > 0xFFFF) goto done;
                    if (any) { p[0] = (uint8_t)slot; p[1] = (uint8_t)(slot >> 8); }
                    break;
                }
                case OP_EnterScope: if (any && !f.nodes[f.scopeAt[at] - 1].real) code[at] = FU_BlockIn; break;
                case OP_ExitScope:
                    if (any && !f.nodes[node].real) { uint32_t n = f.state[at] & 0xFFFF; code[at] = (uint8_t)(n <= 4 ? FU_BlockOut0 + n : FU_BlockOutN); }
                    break;
                default: break;
            }
        }
        if (any) break;
    }
    {
        struct VmBlocks* b = (struct VmBlocks*)vmAlloc(&prog->arena, sizeof(struct VmBlocks));
        b->nodes = (VmNode*)vmAlloc(&prog->arena, f.nnodes * sizeof(VmNode));
        memcpy(b->nodes, f.nodes, f.nnodes * sizeof(VmNode));
        b->marks = (VmMark*)vmAlloc(&prog->arena, c->ncode * sizeof(VmMark));
        for (at = 0, last = VF_STATE(0, 0); at < c->ncode; at++) {
            if (f.state[at]) last = f.state[at];
            b->marks[at].node = (uint16_t)((last >> 16) - 1);
            b->marks[at].n = (uint16_t)last;
        }
        c->blocks = b;
    }
done:
    free(f.state);
    free(f.nodes);
}

/* ---- running ---- */
/* The block an instruction is in, and its variables so far (`at`: a byte of the instruction). */
FIRE_ALWAYS_INLINE FIRE_FN const VmMark* vmBlockAt(const VmChunk* c, const uint8_t* at) { return &c->blocks->marks[at - c->code]; }
/* The lists of the flat block `node` in the scope `s` (made with those of the flat blocks around it). */
static VmBlock* vmBlockOf(Vm* vm, VmScope* s, const VmNode* nodes, uint32_t node) {
    VmBlock* b;
    VmBlock* around;
    for (b = s->blocks; b && nodes[b->node].level > nodes[node].level; b = b->next) {}
    if (b && b->node == node) return b;
    around = nodes[nodes[node].parent].real ? NULL : vmBlockOf(vm, s, nodes, (uint32_t)nodes[node].parent);
    b = vm->freeBlocks;
    if (b) vm->freeBlocks = b->next;
    else if (!(b = (VmBlock*)fire_malloc(sizeof(VmBlock)))) outOfMemory();
    b->own = scopeList(s->own.mark);
    b->own.depth = VM_SCOPE_LIST;
    b->own.parent = around ? &around->own : &s->own;
    b->aside = scopeList(0xFFFFFFFFu);
    b->aside.home = b->own.parent;
    b->node = node;
    b->next = around;   /* (one that is there has all those around it: the new one is the innermost) */
    s->blocks = b;
    s->temp.home = &b->own;
    return b;
}
/* The own list of the block `depth` levels out of the instruction at `at`: of its scope, or of the flat block (made when it has none yet). */
static OwnList* vmOwnAt(Vm* vm, VmFrame* fr, const uint8_t* at, uint32_t depth) {
    const VmChunk* c = fr->chunk;
    VmScope* s = fr->scope;
    if (c->blocks) {
        const VmNode* nodes = c->blocks->nodes;
        uint32_t node = vmBlockAt(c, at)->node;
        while (depth > 0 && nodes[node].parent >= 0) { if (nodes[node].real && s->parent) s = s->parent; node = (uint32_t)nodes[node].parent; depth--; }
        if (!nodes[node].real) return &vmBlockOf(vm, s, nodes, node)->own;
    }
    while (depth-- && s->parent) s = s->parent;
    return &s->own;
}
/* The slot of the scope that holds the variable `slot` of the block of the instruction at `at` (a flat block's variables are slots of the scope around it). */
static uint32_t vmSlotAt(const VmFrame* fr, const uint8_t* at, uint32_t slot) {
    return fr->chunk->blocks ? slot + fr->chunk->blocks->nodes[vmBlockAt(fr->chunk, at)->node].base : slot;
}
/* The list the block of the instruction at `at` owns, only to compare with: that of a flat block that owns nothing is a list with nobody in it. */
static const OwnList* vmOwnSeen(VmFrame* fr, const uint8_t* at) {
    static const OwnList none;
    uint32_t node;
    if (!fr->chunk->blocks || fr->chunk->blocks->nodes[node = vmBlockAt(fr->chunk, at)->node].real) return &fr->scope->own;
    return fr->scope->blocks && fr->scope->blocks->node == node ? &fr->scope->blocks->own : &none;
}
static void vmListMove(OwnList* from, OwnList* to) {
    while (from->head) { Owned* o = from->head; ownUnlink(o); ownLink(to, o); }
}
/* A flat block begins while temporaries of a statement before it wait: they are none of the block's. */
static FIRE_NOINLINE void vmBlockAside(Vm* vm, VmFrame* fr, const uint8_t* ip) {
    vmListMove(&fr->scope->temp, &vmBlockOf(vm, fr->scope, fr->chunk->blocks->nodes, vmBlockAt(fr->chunk, ip)->node)->aside);
}
/* The innermost flat block that has lists ends: its temporaries, what it owns. */
static void vmBlockLeave(Vm* vm, VmScope* s) {
    VmBlock* b = s->blocks;
    leave(&s->temp);
    s->blocks = b->next;
    s->temp.home = b->own.parent;
    leave(&b->own);
    vmListMove(&b->aside, &s->temp);
    b->next = vm->freeBlocks;
    vm->freeBlocks = b;
}
/* All of a scope's flat blocks end with it. */
static FIRE_NOINLINE void scLeaveBlocks(Vm* vm, VmScope* s) { while (s->blocks) vmBlockLeave(vm, s); }
/* BlockOut with something to do: the block at `at` ends (its slots go behind this). */
static FIRE_NOINLINE void vmBlockEnd(Vm* vm, VmFrame* fr, const uint8_t* at) {
    VmScope* s = fr->scope;
    if (s->blocks && s->blocks->node == vmBlockAt(fr->chunk, at)->node) vmBlockLeave(vm, s);
    else leave(&s->temp);
    if (g_pool.top > s->own.mark) poolRelease(s->own.mark);   /* (no operand waits on the stack where a flat block ends) */
}
/* The flat blocks that are open at `at` end, their scope stays (a catch block that an exception leaves: its own scope dies later). */
static void vmBlocksLeave(Vm* vm, VmFrame* fr, const uint8_t* at) {
    const VmChunk* c = fr->chunk;
    const VmMark* m;
    const VmNode* nodes;
    uint32_t node, n;
    VmScope* s = fr->scope;
    if (!c->blocks || at < c->code || at >= c->code + c->ncode) return;
    nodes = c->blocks->nodes;
    m = vmBlockAt(c, at);
    if (nodes[m->node].real) return;
    scLeaveBlocks(vm, s);
    leave(&s->temp);
    for (node = m->node, n = 0; !nodes[node].real; node = (uint32_t)nodes[node].parent) n = nodes[node].at;
    while (s->n > n) release(s->slots[--s->n]);
    s->hi = s->n;
}
/* ClaimToScope of a value that may need an owner, in a function with flat blocks: as the instruction does it with scopes (vm_run.c), but a flat block gets its list only when the
 * value really goes there. `stop`: the scope of the function; `target`: that of a global variable (NULL: g_globalOwn). */
static FIRE_NOINLINE void vmBlockClaim(Vm* vm, VmFrame* fr, const uint8_t* at, uint32_t depth, uint32_t flags, Value v, VmScope* stop, VmScope* target) {
    const VmNode* nodes = fr->chunk->blocks->nodes;
    uint32_t node = vmBlockAt(fr->chunk, at)->node, to = node, k;
    Owned* o = ownedOf(v);
    VmScope* s = fr->scope;
    bool fresh = (flags & 1) && scopeListOf(o) == &s->temp, held = (flags & 2) && depth > 0 && o->owner && !o->owner->holder;
    if (depth == 0xFFFF && (flags & 1)) noteGlobalClaim(v, &s->temp);   /* (rule 10: a fire thread's store into a global moves it there) */
    if (!fresh && !held) return;
    if (fresh) {
        OwnList* list = depth != 0xFFFF ? (depth == 0 && !nodes[node].real ? &vmBlockOf(vm, s, nodes, node)->own : vmOwnAt(vm, fr, at, depth)) : target ? &target->own : g_globalOwn;
        claimToList(v, &s->temp, list);
        return;   /* (it is there now: no scope in between has it) */
    }
    if (depth == 0xFFFF) { if (!target) return; }
    else {
        target = s;
        for (k = depth; k > 0 && nodes[to].parent >= 0; k--) { if (nodes[to].real && target->parent) target = target->parent; to = (uint32_t)nodes[to].parent; }
    }
    for (;; s = s->parent) {
        bool mine = false;
        VmBlock* b;
        if (s == target && depth != 0xFFFF && to == node) return;
        for (b = s->blocks; b && !mine; b = b->next) {
            if (s == target && depth != 0xFFFF && nodes[b->node].level <= nodes[to].level) break;   /* (the target itself, or a block around it) */
            mine = o->owner == &b->own || o->owner == &b->aside;
        }
        if (s != target && o->owner == &s->own) mine = true;
        /* (the temporaries are those of the block the instruction is in) */
        if (o->owner == &s->temp && (s != target || (s == fr->scope && !nodes[node].real))) mine = true;
        if (mine) { OwnList* list = depth != 0xFFFF ? vmOwnAt(vm, fr, at, depth) : &target->own; ownUnlink(o); ownLink(list, o); return; }
        if (s == target || s == stop || !s->parent) return;
    }
}
#define VM_BLOCKS_OF(c) ((c)->blocks != NULL)
#else
#define VM_BLOCKS_OF(c) false
#define scLeaveBlocks(vm, s) ((void)0)
#define vmBlocksLeave(vm, fr, at) ((void)0)
#define vmFlatten(p, c, n, top) ((void)0)
#define vmBlockClaim(vm, fr, at, depth, flags, v, stop, target) ((void)0)
#define vmOwnAt(vm, fr, at, depth) (&scAncestor((fr)->scope, (depth))->own)
#define vmOwnSeen(fr, at) (&(fr)->scope->own)
#define vmSlotAt(fr, at, slot) (slot)
#endif
/* The lists of a scope, the innermost first (`cap`: the room in `lists`). */
static int scLists(VmScope* s, OwnList** lists, int n, int cap) {
#ifdef VM_FUSED
    VmBlock* b;
    if (n < cap) lists[n++] = &s->temp;
    for (b = s->blocks; b; b = b->next) { if (n < cap) lists[n++] = &b->own; if (b->aside.head && n < cap) lists[n++] = &b->aside; }
    if (n < cap) lists[n++] = &s->own;
#else
    if (n + 2 <= cap) { lists[n++] = &s->temp; lists[n++] = &s->own; }
#endif
    return n;
}
/* The code of a function that is called for the first time. */
static FIRE_NOINLINE void vmPrepare(VmProgram* prog, VmChunk* c, uint32_t nslots, bool top) {
#ifdef VM_FUSED
    if (!g_vmPlain) vmFlatten(prog, c, nslots, top);
#else
    (void)prog; (void)nslots; (void)top;
#endif
    vmFuse(c);
}
