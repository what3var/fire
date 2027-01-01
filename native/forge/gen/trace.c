/* native/forge/gen/trace.c - stack traces of exceptions in the native build (docs/spec/STACKTRACE.md section 13).
 * A fire function that can throw keeps a frame on the C stack (`FireTFrame TF`, fire_rt.h), pushed at its start and taken off at every `return`; the code
 * stores the line where a line of the line table begins and at every jump target, the descriptor where a function spans files. The descriptors
 * (`kFI_fN`: the name of the function in a trace, its file) are static data of the module that has the function. A catch block makes the
 * frame of its function the top while it runs (FIRE_TF_CATCH). A function that cannot throw has none. `off` generates none of it, `calls` no lines. */


static bool fgTrIdStart(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
static bool fgTrIdChar(char c) { return fgTrIdStart(c) || (c >= '0' && c <= '9'); }
static bool fgTrSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
static bool fgTrSame(const char* a, const char* b) { return a == b || (a && b && strcmp(a, b) == 0); }

/* The names of functions in a trace: chunk -> name; the first name a chunk gets is its name */
static const char* fgTraceClassDisplay(FgGen* g, const char* name) {
    size_t cut = strcspn(name, "`<");
    return cut > 0 && name[cut] ? fcStrN(g->c, name, cut) : name;
}
static void fgTraceAdd(FgGen* g, const FcProto* p, const char* name) {
    int k;
    if (!fcDictHas(g->traceNames, p->chunk)) fcDictPut(g->traceNames, p->chunk, (void*)name);
    if (p->specializations)
        for (k = 0; k < p->specializations->count; k++) {
            const FcProto* s = (const FcProto*)p->specializations->items[k];
            if (s && !fcDictHas(g->traceNames, s->chunk)) fcDictPut(g->traceNames, s->chunk, (void*)name);
        }
}
static void fgTraceDefaults(FgGen* g, const FcProto* p, const char* init) {
    int k;
    for (k = 0; k < p->paramDefaults->count; k++) {
        const FcProto* d = (const FcProto*)p->paramDefaults->items[k];
        if (d && !fcDictHas(g->traceNames, d->chunk)) fcDictPut(g->traceNames, d->chunk, (void*)init);
    }
}
static void fgTraceNamesBuild(FgGen* g) {
    g->traceNames = fcDictNew(g->c, FC_KEY_PTR);
    fcDictPut(g->traceNames, g->program->program->topLevel, (void*)"<main>");
    FC_DICT_EACH(g->program->program->classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        const char* cls = fgTraceClassDisplay(g, rc->name);
        int k;
        FC_DICT_EACH(rc->methods, m) {
            FcList* protos = (FcList*)m->value;
            const char* name = fcFmt(g->c, "%s.%s", cls, (const char*)m->key);
            for (k = 0; k < protos->count; k++) fgTraceAdd(g, (const FcProto*)protos->items[k], name);
        }
        for (k = 0; k < rc->ctorProtos->count; k++) fgTraceAdd(g, (const FcProto*)rc->ctorProtos->items[k], fcFmt(g->c, "%s.construct", cls));
        for (k = 0; k < rc->extraConstructors->count; k++) fgTraceAdd(g, (const FcProto*)rc->extraConstructors->items[k], fcFmt(g->c, "%s.construct", cls));
        if (rc->destructor) fgTraceAdd(g, rc->destructor, fcFmt(g->c, "%s.destruct", cls));
    }
    /* (the initializers after every member: a member that is also a default value keeps its own name) */
    FC_DICT_EACH(g->program->program->classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        const char* init = fcFmt(g->c, "%s.<init>", fgTraceClassDisplay(g, rc->name));
        int k;
        for (k = 0; k < rc->fieldInits->count; k++) if (rc->fieldInits->items[k]) fgTraceAdd(g, (const FcProto*)rc->fieldInits->items[k], init);
        for (k = 0; k < rc->staticFieldInits->count; k++) if (rc->staticFieldInits->items[k]) fgTraceAdd(g, (const FcProto*)rc->staticFieldInits->items[k], init);
        FC_DICT_EACH(rc->methods, m) {
            FcList* protos = (FcList*)m->value;
            for (k = 0; k < protos->count; k++) fgTraceDefaults(g, (const FcProto*)protos->items[k], init);
        }
        for (k = 0; k < rc->ctorProtos->count; k++) fgTraceDefaults(g, (const FcProto*)rc->ctorProtos->items[k], init);
        for (k = 0; k < rc->extraConstructors->count; k++) fgTraceDefaults(g, (const FcProto*)rc->extraConstructors->items[k], init);
    }
}
/* The name of a function in a trace (a fire body that is no member: `<fire>`). */
static const char* TraceNameOf(FgGen* g, FgFunc* f) {
    const char* name;
    if (f->kind == FK_Main) return "<main>";
    if (!g->traceNames) FG_PERM_DO(fgTraceNamesBuild(g));
    if ((name = (const char*)fcDictGet(g->traceNames, f->chunk)) != NULL) return name;
    return f->kind == FK_FireBody ? "<fire>" : "<lambda>";
}

/* The file of a source as a trace shows it (NULL: the prelude). */
static const char* TraceFileOf(FgGen* g, int src) {
    FcList* files = g->program->traceFiles;
    return files && src >= 0 && src < files->count ? (const char*)files->items[src] : NULL;
}
static int fgTraceIndexOf(FcList* files, const char* file) {
    int i;
    for (i = 0; i < files->count; i++) if (fgTrSame((const char*)files->items[i], file)) return i;
    return -1;
}
/* Where an instruction is for the trace: its source and line - before the first line of a function that is not the top level (the code it runs on entry:
 * the checks of its parameters) the source of that first line and the line negative (`(entry)`, fire_rt.h fire_traceFormat; Chunk.EntryLocation). */
static void TraceLocationOf(FgFunc* f, const FcChunk* chunk, int addr, int* src, int* line) {
    if (f->kind != FK_Main && chunk->lineCount > 0 && addr < chunk->lines[0].offset) { *src = chunk->lines[0].source; *line = -chunk->lines[0].line; return; }
    fgLocation(chunk, addr, src, line);
}
/* The descriptors of a function: one per file its instructions are in, in the order of the code. */
static FcList* TraceFilesOf(FgGen* g, FgFunc* f, FcChunk* chunk, FgCode code) {
    FcList* files = fcListNew(g->c);
    int i, src, line;
    for (i = 0; i < code.n; i++) {
        const char* file;
        TraceLocationOf(f, chunk, code.p[i].addr, &src, &line);
        file = TraceFileOf(g, src);
        if (fgTraceIndexOf(files, file) < 0) fcListAdd(g->c, files, (void*)file);
    }
    if (files->count == 0) fcListAdd(g->c, files, NULL);
    return files;
}

/* Before instruction `i` (pass 2): where a line begins or a jump lands, the line (and the file, if the function has several). */
static void TraceBeforeInstruction(FgGen* g, FgFunc* f, FcChunk* chunk, FgInstr* ins, int i, FgOut* o, bool isTarget, FcList* files) {
    int lo = 0, hi = chunk->lineCount - 1, found = -1, start, src, line;
    const char* file;
    FcBuf text = {0};
    while (lo <= hi) {   /* (Chunk.GetLocationRange) */
        int mid = (lo + hi) >> 1;
        if (chunk->lines[mid].offset <= ins->addr) { found = mid; lo = mid + 1; }
        else hi = mid - 1;
    }
    start = found < 0 ? 0 : chunk->lines[found].offset;
    TraceLocationOf(f, chunk, ins->addr, &src, &line);
    if (!(i == 0 || start == ins->addr || isTarget)) return;
    file = TraceFileOf(g, src);
    fcBufStr(&text, "");
    if (files->count > 1) fcBufFmt(&text, "TF.fn = &kFI_%s[%d]; ", f->name, fgTraceIndexOf(files, file));
    if (TraceLines && file) fcBufFmt(&text, "TF.line = %d; ", line);
    if (text.len > 0) {
        while (text.len > 0 && fgTrSpace(text.p[text.len - 1])) text.len--;
        fcBufStr(&o->code, "    ");
        fcBufPut(&o->code, text.p, text.len);
        fcBufStr(&o->code, "\n");
    }
    fcBufFree(&text);
}

/* The descriptors of a function (before it). */
static const char* TraceTable(FgGen* g, FgFunc* f, FcList* files) {
    FcBuf b = {0};
    const char* name = CString(g, TraceNameOf(g, f));
    int i;
    fcBufFmt(&b, "static const FireFnInfo kFI_%s[] = {", f->name);
    for (i = 0; i < files->count; i++) {
        const char* file = (const char*)files->items[i];
        fcBufFmt(&b, "%s{%s, %s}", i ? ", " : "", name, file ? CString(g, file) : "NULL");
    }
    fcBufStr(&b, "};\n");
    return fcBufDone(g->c, &b);
}

/* The lines that store a position out of the code of a function without a frame (the buffer in place). */
static void TraceStripLines(FcBuf* code) {
    size_t r = 0, w = 0;
    if (!code->p) return;
    while (r < code->len) {
        size_t e = r;
        while (e < code->len && code->p[e] != '\n') e++;
        if (e < code->len) e++;   /* (with its line feed) */
        if (!(e - r >= 7 && memcmp(code->p + r, "    TF.", 7) == 0)) {
            if (w != r) memmove(code->p + w, code->p + r, e - r);
            w += e - r;
        }
        r = e;
    }
    code->len = w;
    if (code->p) code->p[w] = 0;
}

/* The function cannot throw: what its code calls is a C keyword, a constructor of a scalar Value, itself, or functions without frames. */
static bool TraceCannotThrow(FgGen* g, FgFunc* f, const char* code) {
    /* (the guards at the entry - FIRE_STACK_LOW, fire_guardTrip, with threads the safe point FIRE_POLL_GUARD - throw before the frame would be pushed: the function that trips is not in the trace,
     * as in the VM (vm->traceSkip); it does not make a frame) */
    static const char* const pure[] = { "if", "while", "for", "switch", "return", "sizeof", "Int", "Float", "Bool", "Undef", "FIRE_LIKELY", "FIRE_UNLIKELY",
        "FIRE_STACK_LOW", "fire_guardTrip", "FIRE_UW", "FIRE_UWR", "FIRE_STACK_GUARD", "FIRE_POLL_GUARD" };
    size_t i = 0, n = strlen(code), k;
    if (!g->traceCallees || g->traceCalleesCount != g->funcs->count) {
        /* (the functions are only ever appended: the ones added since the last time join the table - the same table as made anew, without making it
         * anew for each new function) */
        int j = 0;
        fgPermIn(g);   /* (made once, for the whole generation) */
        if (!g->traceCallees || g->traceCalleesCount > g->funcs->count) g->traceCallees = fcDictNew(g->c, FC_KEY_STR);
        else j = g->traceCalleesCount;
        for (; j < g->funcs->count; j++) {
            FgFunc* h = (FgFunc*)g->funcs->items[j];
            const char* cn = fcFmt(g->c, "%s_c", h->name);
            if (!fcDictHas(g->traceCallees, h->name)) fcDictPut(g->traceCallees, h->name, (void*)h->name);
            if (!fcDictHas(g->traceCallees, cn)) fcDictPut(g->traceCallees, cn, (void*)h->name);
        }
        g->traceCalleesCount = g->funcs->count;
        fgPermOut(g);
    }
    while (i < n) {
        char c = code[i];
        size_t s, j;
        const char* id;
        const char* callee;
        void* frameless;
        bool known;
        if (c == '"' || c == '\'') {
            for (i++; i < n && code[i] != c; i++) if (code[i] == '\\') i++;
            i++;
            continue;
        }
        if (c == '/' && i + 1 < n && code[i + 1] == '/') { while (i < n && code[i] != '\n') i++; continue; }
        if (c == '#' && (i == 0 || code[i - 1] == '\n')) { while (i < n && code[i] != '\n') i++; continue; }
        if (!fgTrIdStart(c)) { i++; continue; }
        s = i;
        while (i < n && fgTrIdChar(code[i])) i++;
        j = i;
        while (j < n && code[j] == ' ') j++;
        if (j >= n || code[j] != '(') continue;
        known = false;
        for (k = 0; k < sizeof pure / sizeof pure[0]; k++) if (strlen(pure[k]) == i - s && memcmp(pure[k], code + s, i - s) == 0) known = true;
        if (known) continue;
        id = fcStrN(FG_TMP, code + s, i - s);   /* (only for the lookup) */
        if (!(callee = (const char*)fcDictGet(g->traceCallees, id))) return false;
        if (streq0(callee, f->name)) continue;
        if (!g->traceFrameless || !fcDictTry(g->traceFrameless, callee, &frameless) || !FC_VALI(frameless)) return false;
    }
    return true;
}

/* ---- a recursion that has nothing to clean up (docs/spec/TYPED_CODEGEN.md) ----
 * `return Fib(n - 1) + Fib(n - 2)` in a function without a frame: behind its last call of itself it only computes with C numbers and returns. Whoever called it tests what
 * unwinds before looking at the result, so the test behind that call says nothing - and without it the C compiler makes the last call a loop (a third of the time, as the
 * same in C). Only behind another call of itself on the same way: a recursion that never ends still ends with the StackOverflowException, in that other call. */
static bool RecursionPlain(const char* p, size_t n) {   /* (`s0_n = ...;`, `return ...;` without a call) */
    size_t i = 0, k;
    bool result = n >= 7 && memcmp(p, "return ", 7) == 0;
    if (!result) {
        if (n == 0 || (p[0] != 's' && p[0] != 'P') || !(p[1] >= '0' && p[1] <= '9')) return false;
        while (i < n && fgTrIdChar(p[i])) i++;
        if (i + 3 > n || memcmp(p + i, " = ", 3) != 0) return false;
    }
    for (k = i; k < n; k++) {
        if (p[k] == '{' || p[k] == '"' || p[k] == '\'' || p[k] == '[' || p[k] == '&' || p[k] == '/' || p[k] == '%' || (p[k] == ';' && k + 1 < n) || (p[k] == '-' && k + 1 < n && p[k + 1] == '>')) return false;
        if (p[k] == '(' && k > 0 && fgTrIdChar(p[k - 1])) return false;
    }
    return p[n - 1] == ';';
}
static void RecursionEnd(FgGen* g, FgFunc* f, FcBuf* code) {
    const char* call = fcFmt(g->c, " = %s(", CName(g, f));
    size_t at = 0, test = 0, testLen = 0;   /* (the last test behind a call of itself, when another call came before) */
    bool called = false, before = false;
    while (code->p && at < code->len) {
        char* p = code->p + at;
        size_t n = strcspn(p, "\n"), k = 0;
        at += n + (at + n < code->len ? 1 : 0);
        while (k < n && p[k] == ' ') k++;
        p += k; n -= k;
        if (n == 0 || p[0] == '#') continue;
        if (p[0] == 's' && p[n - 1] == ';' && memchr(p, '{', n) == NULL && (k = strcspn(p, " ")) < n && strncmp(p + k, call, strlen(call)) == 0) { before = called || before; called = true; testLen = 0; continue; }
        if (n > 9 && memcmp(p, "FIRE_UW(U", 9) == 0 && p[n - 1] == ';') {
            if (called && before) { test = (size_t)(p - code->p); testLen = n; }
            before = before || called;
            called = false;
            continue;
        }
        if (RecursionPlain(p, n)) {
            if (memcmp(p, "return ", n < 7 ? n : 7) != 0) continue;
            if (testLen > 0) memset(code->p + test, ' ', testLen);
        }
        called = before = false;   /* (a jump, a label, any other statement) */
        testLen = 0;
    }
}

/* ---- functions that push their frame only where something can throw (docs/spec/TYPED_CODEGEN.md, package F) ----
 * A small function whose code calls nothing but what cannot throw and, on its rare paths, helpers of the runtime that can - the `add` behind the sum of two ints, the
 * DestroyedException of `this`, the check of a parameter that failed - keeps no frame: each of these calls pushes it, stores the line, calls and takes it off again. The
 * trace is the same. It needs no guard of the stack at its entry either: it enters no fire function, and what a helper enters (an operator of a class) comes after the guard
 * in front of the helper. With threads its entry is no safe point: it has no loop (pollLoop is no quiet name) and enters no fire function, so the next one is near. */
typedef struct FgRareCall { const char* name; bool cond; } FgRareCall;
static const FgRareCall fgRareCalls[] = {
    { "add", false }, { "sub", false }, { "mul", false }, { "divide", false }, { "modulo", false }, { "destroyedError", false }, { "guardSlotV", false }, { "guardKind", false },
    { "guardKindNN", false }, { "guardStr", false }, { "missingMethod", false }, { "missingField", false }, { "divideByZero", false }, { "lt", true }, { "le", true }, { "gt", true }, { "ge", true }, { "truthy", true }, { "typeArray", true }, { "aget_gs", false } };
/* (what never throws, runs no fire code and looks at no frame - besides the names of TraceCannotThrow) */
static bool fgTrQuiet(const char* p, size_t n) {
    static const char* const quiet[] = { "if", "while", "for", "switch", "return", "sizeof", "Int", "Float", "Bool", "Undef", "Char", "WordV", "EnumV", "StrV", "FIRE_LIKELY", "FIRE_UNLIKELY", "FIRE_UW", "FIRE_UWR",
        "FIRE_STACK_GUARD", "FIRE_HDR", "IntOp", "IntOp1", "objFields", "objRaw", "objAt", "objLive", "leafAlive", "strOf", "arrOf", "bufOf", "strEq", "sameLeaf", "accTakeHandOff", "fatal", "arrPackedAt", "arrPackedGet", "retain", "FIRE_POLL_GUARD", "FIRE_SELF_GUARD", "fieldTaken", "FIRE_FLAGS_READ", "IntW", "FIRE_CC_FEQ", "foreignObj", "leafAliveP", "targSame" };
    size_t k;
    for (k = 0; k < sizeof quiet / sizeof quiet[0]; k++) if (strlen(quiet[k]) == n && memcmp(quiet[k], p, n) == 0) return true;
    return false;
}
/* (the tests FIRE_TYPE_ASSERT writes in front of the slots: with them the same functions have no frame, so that they are what it tests) */
static bool fgTrAssert(FgGen* g, const char* p, size_t n) {
    static const char* const names[] = { "fprintf", "fflush", "abort", "kindName" };
    size_t k;
    if (!g->typeAssert) return false;
    for (k = 0; k < sizeof names / sizeof names[0]; k++) if (strlen(names[k]) == n && memcmp(names[k], p, n) == 0) return true;
    return n > 5 && memcmp(p, "isof_", 5) == 0;
}
/* Does the call at `at` stand where the code seldom comes: behind the `:` of a condition, behind an `else`, in an `if (FIRE_UNLIKELY(...))` or in a block of one of
 * them? (Only a question of speed: a call that is framed is right wherever it stands.) */
static bool fgTrRareStart(const char* p) { return strncmp(p, "if (FIRE_UNLIKELY(", 18) == 0 || strncmp(p, "else ", 5) == 0; }
static bool fgTrRareAt(const char* code, size_t at) {
    size_t i = at, w;
    int depth = 0;
    while (i > 0 && code[i - 1] == ' ') i--;
    if (i > 0 && code[i - 1] == ':') return true;
    for (w = 0; i > 0 && code[i - 1] != '\n'; i--) {
        char c = code[i - 1];
        if (c != ';' && c != '{' && c != '}') continue;
        if (depth == 0 && w == 0) {   /* (the start of the statement the call is in) */
            for (w = i; code[w] == ' '; w++) {}
            if (fgTrRareStart(code + w)) return true;
        }
        if (c == '}') depth++;
        else if (c == '{' && depth > 0) depth--;
        else if (c == '{') {   /* (a block around it: what stands before it) */
            size_t e = i - 1, k = e;
            while (k > 0 && code[k - 1] != ';' && code[k - 1] != '{' && code[k - 1] != '}' && code[k - 1] != '\n') k--;
            while (code[k] == ' ') k++;
            if (k < e && fgTrRareStart(code + k)) return true;
        }
    }
    if (w == 0 && depth == 0) { while (code[i] == ' ') i++; return fgTrRareStart(code + i); }
    return false;
}
/* The end of the argument list that starts at the `(` at `i`, behind its `)`; 0: none, or something in it that has to be framed itself */
static size_t fgTrArgsEnd(const char* code, size_t i, size_t n) {
    int depth = 0;
    while (i < n) {
        char c = code[i];
        if (c == '"' || c == '\'') {
            for (i++; i < n && code[i] != c; i++) if (code[i] == '\\') i++;
            i++;
            continue;
        }
        if (fgTrIdStart(c)) {
            size_t s = i;
            while (i < n && fgTrIdChar(code[i])) i++;
            if (i < n && code[i] == '(' && !fgTrQuiet(code + s, i - s)) return 0;
            continue;
        }
        if (c == '(') depth++;
        else if (c == ')' && --depth == 0) return i + 1;
        else if (c == '\n' || c == ';') return 0;
        i++;
    }
    return 0;
}
/* The code with its rare calls framed (into `out`); false: the function needs its frame all the time. Where `out` is NULL it only looks. `calls`: the number of them */
static bool TraceRareCalls(FgGen* g, FgFunc* f, const char* code, FcBuf* out, int* calls) {
    size_t i = 0, n = strlen(code), copied = 0, k;
    const char* line = "0";
    while (i < n) {
        char c = code[i];
        size_t s, end;
        if (c == '"' || c == '\'') {
            for (i++; i < n && code[i] != c; i++) if (code[i] == '\\') i++;
            i++;
            continue;
        }
        if (c == '/' && i + 1 < n && code[i + 1] == '/') { while (i < n && code[i] != '\n') i++; continue; }
        if (c == '#' && (i == 0 || code[i - 1] == '\n')) { while (i < n && code[i] != '\n') i++; continue; }
        if (!fgTrIdStart(c)) { i++; continue; }
        s = i;
        while (i < n && fgTrIdChar(code[i])) i++;
        if (i - s == 2 && code[s] == 'T' && code[s + 1] == 'F' && code[i] == '.') {   /* (`TF.line = n;` - of a function whose code is of several files the frame says the file too: it keeps it) */
            if (strncmp(code + i, ".line = ", 8) != 0) return false;
            line = fcStrN(FG_TMP, code + i + 8, strcspn(code + i + 8, ";"));
            i += 8;
            continue;
        }
        if (i >= n || code[i] != '(' || fgTrQuiet(code + s, i - s) || fgTrAssert(g, code + s, i - s)) continue;
        for (k = 0; k < sizeof fgRareCalls / sizeof fgRareCalls[0]; k++) if (strlen(fgRareCalls[k].name) == i - s && memcmp(fgRareCalls[k].name, code + s, i - s) == 0) break;
        if (k == sizeof fgRareCalls / sizeof fgRareCalls[0] || !fgTrRareAt(code, s) || (end = fgTrArgsEnd(code, i, n)) == 0) return false;
        ++*calls;
        if (out) {
            const char* r = fgRareCalls[k].cond ? "tfb_" : "tfv_";
            fcBufPut(out, code + copied, s - copied);
            fcBufFmt(out, "(FIRE_TF_RARE(TF, &kFI_%s[0], %s%s) ? %s : (%s = ", f->name, line, g->program->noStackGuard ? ", 0" : ", FIRE_STACK_LOW()", fgRareCalls[k].cond ? "false" : "Undef()", r);
            fcBufPut(out, code + s, end - s);
            fcBufFmt(out, ", FIRE_TF_LEAVE(TF), %s))", r);
        }
        copied = i = end;
    }
    if (out) fcBufPut(out, code + copied, n - copied);
    return true;
}
/* Is `f` such a function? `head`: its code in front of the body, which has nothing to frame. The body - `code`, `tail` - is written anew then;
 * `framed`: it has a call that pushes the frame. */
static bool TraceRare(FgGen* g, FgFunc* f, const char* head, FcBuf* code, FcBuf* tail, bool* framed) {
    int none = 0, calls = 0;
    FcBuf a = {0}, b = {0};
    if (g->program->optimize != 0 || fgIsTop(f) || f->chunk->len > 160) return false;
    if (!TraceRareCalls(g, f, head, NULL, &none) || none != 0) return false;
    if (!TraceRareCalls(g, f, code->p ? code->p : "", NULL, &calls) || !TraceRareCalls(g, f, tail->p ? tail->p : "", NULL, &calls) || calls > 8) return false;
    *framed = calls > 0;
    fcBufStr(&a, ""); fcBufStr(&b, "");
    TraceRareCalls(g, f, code->p ? code->p : "", &a, &calls);
    TraceRareCalls(g, f, tail->p ? tail->p : "", &b, &calls);
    fcBufFree(code); fcBufFree(tail);
    *code = a; *tail = b;
    TraceStripLines(code); TraceStripLines(tail);
    return true;
}

/* Notes whether the function has a frame; a change is another round. */
static void TraceNoteFrameless(FgGen* g, FgFunc* f, bool frameless) {
    void* known;
    bool before;
    if (!g->traceFrameless) g->traceFrameless = FG_PERM(FcDict*, fcDictNew(g->c, FC_KEY_STR));
    before = fcDictTry(g->traceFrameless, f->name, &known) && FC_VALI(known);
    fcDictPut(g->traceFrameless, f->name, FC_IVAL(frameless ? 1 : 0));
    if (before != frameless) g->version++;
}

/* `^\s*(?:[A-Za-z_][A-Za-z0-9_]*|Undef\(\)|-?[0-9][0-9A-Za-z.]*|\([A-Za-z_][A-Za-z0-9_ ]*\)\s*-?[0-9][0-9A-Za-z.]*)\s*$` - a simple return: it cannot throw */
static bool fgTrEndsHere(const char* p, const char* end) { while (p < end && fgTrSpace(*p)) p++; return p == end; }
static const char* fgTrNumber(const char* p, const char* end) {
    if (p < end && *p == '-') p++;
    if (!(p < end && *p >= '0' && *p <= '9')) return NULL;
    while (p < end && (fgTrIdChar(*p) || *p == '.')) p++;
    return p;
}
static bool TraceSimpleReturn(const char* s, size_t n) {
    const char* p = s;
    const char* end = s + n;
    const char* q;
    while (p < end && fgTrSpace(*p)) p++;
    if (p < end && fgTrIdStart(*p)) {
        q = p;
        while (q < end && fgTrIdChar(*q)) q++;
        if (fgTrEndsHere(q, end)) return true;
    }
    if ((size_t)(end - p) >= 7 && memcmp(p, "Undef()", 7) == 0 && fgTrEndsHere(p + 7, end)) return true;
    if ((q = fgTrNumber(p, end)) != NULL && fgTrEndsHere(q, end)) return true;
    if (p < end && *p == '(' && p + 1 < end && fgTrIdStart(p[1])) {
        q = p + 2;
        while (q < end && (fgTrIdChar(*q) || *q == ' ')) q++;
        if (q < end && *q == ')') {
            q++;
            while (q < end && fgTrSpace(*q)) q++;
            if ((q = fgTrNumber(q, end)) != NULL && fgTrEndsHere(q, end)) return true;
        }
    }
    return false;
}

/* Every `return x;` of `code` takes the frame off first: `{ leave; return x; }` - a value that is no variable or constant is computed before
 * (`{ type r_tf = x; leave; return r_tf; }`: a call in it still has the frame below it). */
static const char* TraceReturns(FgGen* g, const char* code, const char* leave, const char* retType) {
    FcBuf sb = {0};
    size_t i = 0, n = strlen(code), copied = 0;
    if (!strstr(code, "return")) return code;
    fcBufStr(&sb, "");
    while (i < n) {
        char c = code[i];
        size_t s, j;
        int depth = 0;
        if (c == '"' || c == '\'') {
            for (i++; i < n && code[i] != c; i++) if (code[i] == '\\') i++;
            i++;
            continue;
        }
        if (c == '/' && i + 1 < n && code[i + 1] == '/') { while (i < n && code[i] != '\n') i++; continue; }
        if (c == '#' && (i == 0 || code[i - 1] == '\n')) { while (i < n && code[i] != '\n') i++; continue; }
        if (!fgTrIdStart(c)) { i++; continue; }
        s = i;
        while (i < n && fgTrIdChar(code[i])) i++;
        if (i - s != 6 || memcmp(code + s, "return", 6) != 0) continue;
        /* the end of the statement: the `;` outside of brackets and literals */
        j = i;
        while (j < n) {
            char d = code[j];
            if (d == '"' || d == '\'') {
                for (j++; j < n && code[j] != d; j++) if (code[j] == '\\') j++;
                j++;
                continue;
            }
            if (d == '(' || d == '[' || d == '{') depth++;
            else if (d == ')' || d == ']' || d == '}') depth--;
            else if (d == ';' && depth <= 0) break;
            j++;
        }
        if (j >= n) break;
        fcBufPut(&sb, code + copied, s - copied);
        if (fgTrEndsHere(code + i, code + j)) fcBufFmt(&sb, "{ %s; return; }", leave);
        else if (TraceSimpleReturn(code + i, j - i) || !retType) { fcBufFmt(&sb, "{ %s; return", leave); fcBufPut(&sb, code + i, j - i); fcBufStr(&sb, "; }"); }
        else { fcBufFmt(&sb, "{ %s r_tf =", retType); fcBufPut(&sb, code + i, j - i); fcBufFmt(&sb, "; %s; return r_tf; }", leave); }
        copied = j + 1;
        i = j + 1;
    }
    fcBufPut(&sb, code + copied, n - copied);
    return fcBufDone(FG_TMP, &sb);   /* (its callers copy it into the function's code) */
}

/* Around the call of a native of a package or of the windows bridge (they can call back into fire: fire_cbCall): the native whose callbacks get its frame -
 * `at __GRPHWinTick (native)` (fire_rt.h FIRE_TF_NAT). Not for a typed native whose C number is a scalar of the code, not for the graphics bridge. */
static const char* TraceNat(FgGen* g, const char* native) { return TraceOn ? fcFmt(g->c, "FIRE_TF_NAT(%s); ", CString(g, native)) : ""; }
static const char* TraceNatEnd(FgGen* g) { return TraceOn ? " FIRE_TF_NAT_END();" : ""; }

/* `fire`: where it stands, as the line of the thread names it (`main.fire:40`; `prelude`; without the line with `calls`). */
static const char* TraceStartAt(FgGen* g, FcChunk* chunk, FgInstr* ins) {
    int src, line;
    const char* file;
    const char* where;
    if (!TraceOn) return "";
    fgLocation(chunk, ins->addr, &src, &line);
    file = TraceFileOf(g, src);
    where = !file ? "prelude" : TraceLines && line > 0 ? fcFmt(g->c, "%s:%d", file, line) : file;
    return fcFmt(g->c, "g_traceStartAt = %s; ", CString(g, where));
}
