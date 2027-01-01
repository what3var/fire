/* fire VM in C: the instructions of a function are joined when it is called for the first time (docs/spec/VM_C.md "Verbundene Befehle") - `i < n` with the jump
 * behind it, `this.x`, `a + b` of two variables, the end of a loop. No change of the format: the bytes in a .fbc and what forge writes are the same.
 *
 * A group of instructions that often follow each other gets the opcode of a joined one (behind the last of opcodes.def, never in a file) - in its FIRST byte only. All bytes behind it stay:
 * the joined instruction reads its operands there, a jump into the middle of the group finds the instructions it knows, and so do the line tables, the exception
 * tables and the inline caches. A joined instruction does the usual case at once (plain numbers, no temporaries, a class seen before) and touches nothing before it knows
 * that it is one; else it goes to the first instruction of the group, and the group runs as it was written - with its exceptions, their lines, units, operators, all of
 * it. So nothing here can throw, and there is no safe point inside a group.
 *
 * Whoever looks at a single instruction - the debugger, a thread that waits for a section of the globals - sees the one that was written: with g_vmLook the
 * interpreter runs the plain instructions (vmPlainOp), and a program under a debugger is not changed at all. FIRE_VM_SMALL (a small target) leaves all this out. */

/* the operands of an opcode (native/tables/opcodes.def): a character each, its size in bytes; NULL: no opcode */
static const char* const g_vmOpOperands[] = {
#define FIRE_OP(name, number, operands, feature) [number] = operands,
#include "../tables/opcodes.def"
#undef FIRE_OP
};
#define VM_NOPS ((uint32_t)(sizeof g_vmOpOperands / sizeof g_vmOpOperands[0]))

static bool g_vmPlain;   /* the program runs under a debugger: its instructions stay as they are (vmDbgBegin) */

#ifndef FIRE_VM_SMALL
#define VM_FUSED 1
#endif

/* X(name, the first instruction of the group). Operands: L a variable of a scope, C a constant (a plain number), G a global variable, S the stack */
#define VM_FUSES(X) \
    X(AddLL, LoadLocal) X(AddLC, LoadLocal) X(AddSL, LoadLocal) X(AddSC, LoadConst) \
    X(SubLL, LoadLocal) X(SubLC, LoadLocal) X(SubSL, LoadLocal) X(SubSC, LoadConst) \
    X(MulLL, LoadLocal) X(MulLC, LoadLocal) X(MulSL, LoadLocal) X(MulSC, LoadConst) \
    X(ModLC, LoadLocal) X(ModSC, LoadConst) \
    X(TestLL, LoadLocal) X(TestLC, LoadLocal) X(TestLG, LoadLocal) X(TestSL, LoadLocal) X(TestSC, LoadConst) X(TestLt, Lt) X(TestLtEq, LtEq) X(TestGt, Gt) X(TestGtEq, GtEq) \
    X(TestEq, Eq) X(TestNotEq, NotEq) \
    X(PushLL, LoadLocal) X(ElemL, LoadLocal) X(FieldThis, LoadThis) X(FieldL, LoadLocal) X(StepThis, LoadThis) \
    X(Declare, ClaimToScope) X(StoreL, ClaimToScope) X(StoreG, ClaimToScope) X(PopTemps, Pop) X(LoopEnd, ArithLocalConstPop)
enum { FU_FIRST_ = (int)VM_NOPS - 1,   /* (they begin behind the last opcode of the table, a new opcode moves them) */
#define X(name, first) FU_##name,
VM_FUSES(X)
#undef X
    FU_END_ };
/* ... and behind them the begin and the end of a block without a scope of its own (vm_block.c; BlockOut0 to 4: its number of variables). They are no joined instructions: they stand for
 * EnterScope and ExitScope for good, the instructions in the block are changed with them. */
enum { FU_BlockIn = FU_END_, FU_BlockOut0, FU_BlockOut1, FU_BlockOut2, FU_BlockOut3, FU_BlockOut4, FU_BlockOutN, FU_LAST_ };
typedef char vmFusesFit[FU_LAST_ <= 256 ? 1 : -1];   /* (an opcode is a byte) */
#ifdef VM_FUSED
static const uint8_t g_vmFusedFirst[] = {
#define X(name, first) OP_##first,
VM_FUSES(X)
#undef X
};
/* The instruction as it was written. */
FIRE_ALWAYS_INLINE FIRE_FN uint32_t vmPlainOp(uint32_t op) { return op > FU_FIRST_ && op < FU_END_ ? g_vmFusedFirst[op - FU_FIRST_ - 1] : op; }

/* ... as it stands in the file. */
static uint32_t vmFileOp(uint32_t op) { return op == FU_BlockIn ? OP_EnterScope : op > FU_BlockIn && op < FU_LAST_ ? OP_ExitScope : vmPlainOp(op); }

/* the size of the instruction at `at` (0: unknown) */
static uint32_t vmOpSize(const VmChunk* c, uint32_t at) {
    uint32_t op = vmFileOp(c->code[at]), n = 1, k;
    const char* s = op < VM_NOPS ? g_vmOpOperands[op] : NULL;
    if (!s) return 0;
    for (k = 0; s[k]; k++) {
        if (op == OP_RegisterThreadsCatch && k == 2 && at + 5 <= c->ncode && (c->code[at + 3] | c->code[at + 4]) == 0) break;   /* (without a variable it ends here) */
        n += s[k] == '1' ? 1u : 2u;
    }
    return n;
}
static bool vmFuseNumber(const VmChunk* c, uint32_t at) {   /* (the constant of the LoadConst at `at`: a plain number) */
    uint32_t i = c->code[at + 1] | ((uint32_t)c->code[at + 2] << 8);
    const Value* v = &c->k[i];
    return i < c->nk && (v->kind == K_Int || v->kind == K_Float) && v->unit == 0 && v->wide == 0 && v->reserved == 0;
}
#define VF_CMP(op) ((op) >= OP_Eq && (op) <= OP_GtEq)
/* `[ReleaseTemps] JumpIfFalse <forward>` at `at`? */
static bool vmFuseTest(const VmChunk* c, uint32_t at) {
    const uint8_t* b = c->code;
    if (at < c->ncode && b[at] == OP_ReleaseTemps) at++;
    return at + 3 <= c->ncode && b[at] == OP_JumpIfFalse && (b[at + 1] | ((uint32_t)b[at + 2] << 8)) > at;
}
/* The joined instruction for the group that begins at `at`, 0: none; `len`: the bytes of the group. (`tail`: asked for the second of two variables) */
static uint32_t vmFuseAt(const VmChunk* c, uint32_t at, uint32_t* len, bool tail) {
    const uint8_t* b = c->code + at;
    uint32_t left = c->ncode - at;   /* (behind the end stands a Halt) */
#define OPS(i) ((i) < left ? b[i] : (uint32_t)OP_Halt)
    switch (b[0]) {
        case OP_LoadLocal: {
            uint32_t second = OPS(5), n = second == OP_LoadLocal ? 10 : 8;
            if (second == OP_LoadLocal || second == OP_LoadConst || second == OP_LoadGlobal) {
                uint32_t op = OPS(n);
                bool number = second != OP_LoadConst || vmFuseNumber(c, at + 5);
                *len = n + 1;
                if (VF_CMP(op) && number && vmFuseTest(c, at + n + 1)) return second == OP_LoadLocal ? FU_TestLL : second == OP_LoadConst ? FU_TestLC : FU_TestLG;
                if (second != OP_LoadGlobal && number) {
                    bool l = second == OP_LoadLocal;
                    if (op == OP_Add) return l ? FU_AddLL : FU_AddLC;
                    if (op == OP_Sub) return l ? FU_SubLL : FU_SubLC;
                    if (op == OP_Mul) return l ? FU_MulLL : FU_MulLC;
                    if (op == OP_Mod && !l) return FU_ModLC;
                }
            }
            *len = 6;
            if (second == OP_GetField) { *len = 8; return FU_FieldL; }
            if (second == OP_Add) return FU_AddSL;
            if (second == OP_Sub) return FU_SubSL;
            if (second == OP_Mul) return FU_MulSL;
            if (second == OP_ArrayGet) return FU_ElemL;
            if (VF_CMP(second) && vmFuseTest(c, at + 6)) return FU_TestSL;
            /* (two variables: only when nothing better begins with the second) */
            if (second == OP_LoadLocal) { uint32_t l2; uint32_t f = tail ? 0 : vmFuseAt(c, at + 5, &l2, true); if (f == 0 || f == FU_PushLL) { *len = 10; return FU_PushLL; } }
            return 0;
        }
        case OP_LoadConst: {
            uint32_t op = OPS(3);
            if (!vmFuseNumber(c, at)) return 0;
            *len = 4;
            if (op == OP_Add) return FU_AddSC;
            if (op == OP_Sub) return FU_SubSC;
            if (op == OP_Mul) return FU_MulSC;
            if (op == OP_Mod) return FU_ModSC;
            if (VF_CMP(op) && vmFuseTest(c, at + 4)) return FU_TestSC;
            return 0;
        }
        case OP_Lt: case OP_LtEq: case OP_Gt: case OP_GtEq: case OP_Eq: case OP_NotEq:
            *len = 1;
            if (!vmFuseTest(c, at + 1)) return 0;
            switch (b[0]) { case OP_Lt: return FU_TestLt; case OP_LtEq: return FU_TestLtEq; case OP_Gt: return FU_TestGt; case OP_GtEq: return FU_TestGtEq; case OP_Eq: return FU_TestEq; default: return FU_TestNotEq; }
        case OP_LoadThis:
            /* (`this.x++`, `this.x += 1` as a statement: LoadThis, Dup, GetField x, Dup, LoadConst, ArithChecked, RotateUnderTop, SetField x, Pop, Pop) */
            if (OPS(1) == OP_Dup && OPS(2) == OP_GetField && OPS(5) == OP_Dup && OPS(6) == OP_LoadConst && OPS(9) == OP_ArithChecked && (b[10] == OP_StepAdd || b[10] == OP_StepSub || b[10] == OP_Add || b[10] == OP_Sub)
                && OPS(11) == OP_RotateUnderTop && OPS(12) == OP_SetField && OPS(15) == OP_Pop && OPS(16) == OP_Pop && vmFuseNumber(c, at + 6)) { *len = 17; return FU_StepThis; }
            *len = 4;
            return OPS(1) == OP_GetField ? FU_FieldThis : 0;
        case OP_ClaimToScope:
            if (OPS(4) == OP_DeclareLocal) { *len = 5; return FU_Declare; }
            if (OPS(4) == OP_StoreLocalPop) { *len = 9; return FU_StoreL; }
            if (OPS(4) == OP_StoreGlobalPop) { *len = 7; return FU_StoreG; }
            return 0;
        case OP_Pop: *len = 2; return OPS(1) == OP_ReleaseTemps ? FU_PopTemps : 0;
        case OP_ArithLocalConstPop: {
            uint32_t n = OPS(8) == OP_ReleaseTemps ? 9 : 8;
            const Value* k = &c->k[b[5] | ((uint32_t)b[6] << 8)];
            *len = n + 3;
            return OPS(n) == OP_Jump && k->kind == K_Int && k->unit == 0 && k->wide == 0 && k->reserved == 0 ? FU_LoopEnd : 0;
        }
        default: return 0;
    }
#undef OPS
}
/* The code of a function that is called for the first time (its bytes are the program's own copy, vm_load.c). */
static FIRE_NOINLINE void vmFuse(VmChunk* c) {
    uint8_t* code = (uint8_t*)(uintptr_t)c->code;
    uint32_t at = 0;
    c->fused = 1;
    if (g_vmPlain) return;   /* (a debugger) */
    while (at < c->ncode) {
        uint32_t len = 0, op = vmFuseAt(c, at, &len, false), n;
        if (op) { code[at] = (uint8_t)op; at += len; continue; }
        if ((n = vmOpSize(c, at)) == 0) return;
        at += n;
    }
}
#else
#define vmPlainOp(op) (op)
#define vmFileOp(op) (op)
#define vmFuse(c) ((c)->fused = 1)
#endif
