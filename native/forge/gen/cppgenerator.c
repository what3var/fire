/* native/forge/gen/cppgenerator.c - the generator bytecode -> C, part 1: the registries (strings, units, enums), the specialisations of generic
 * methods, classes, fields and their layout, the static types, the guards of declarations, the type arguments, `inline c`, access, the natives of
 * the packages, the units of a demand. The roles of the modules (Modular, LibraryRole, Px): gen/modules.c. */

#define FG_SPEC(text) fgParseSpec(g->c, g->specCache, g->condCache, (text))
#define FG_NAMES(rc) fgFlattenedFieldNames(g->c, g->rtNames, (rc))
#define FG_INDEX(rc) fgFieldIndex(g->c, g->rtNames, g->rtIndex, (rc))
#define FG_FIND(rc, name, argc) fgFindMethodWithAccess(g->c, g->rtCands, (rc), (name), (argc))
#define FG_OVERLOADED(rc, name, argc) fgIsTypeOverloaded(g->c, g->rtCands, (rc), (name), (argc))
#define FG_INTERNAL(...) fcThrow(g->c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(g->c, __VA_ARGS__))
#define FG_NOTSUP(...) fcThrow(g->c, FC_ERR_NATIVE, 0, 0, NULL, fcFmt(g->c, __VA_ARGS__))
/* The lock of the tables: when the rounds are over (Run), each table is written once. What the code asks for after that would be missing in it - a name the C compiler
 * does not know, or a number past the end of the table that nobody notices. The functions that give out the entries (fgNewEntry) stop there, with the entry; whoever
 * writes a table says so before its first row (fgTableWritten). The remedy is to ask for the entry in the rounds, with the text that needs it. */
static void fgTableWritten(FgGen* g, FgTable table) { if (g->settled) g->written |= 1u << table; }
static void fgNewEntry(FgGen* g, FgTable table, const char* entry) {
    static const char* const names[FGT_COUNT] = { "classes", "functions", "dispatchers", "fields", "static fields", "strings", "units", "unit factors", "type arguments", "arrays", "enums" };
    if ((g->written >> table) & 1) FG_INTERNAL("the generator asks for '%s' after it wrote the table of the %s", entry ? entry : "?", names[table]);
}

/* the kinds of the static types (see "Static types of values" below) */
enum { KindUnknown = 0, KindInt = 1, KindFloat = 2, KindBool = 3, KindObj = 4, KindWord = 5, KindBuf = 6, KindArr = 7,
    KindLam = 8,   /* (a lambda made from one literal of the program - its unit is the number of the function + 1) */
    /* (these three are never C numbers, only Values of a known kind: for the comparisons. KindEnum: its unit is the name of the enum, as of an object type) */
    KindStr = 9, KindChar = 10, KindEnum = 11 };
enum { BufBytes = 1, BufWords = 2 };
enum { TypeUnknown = 0, NullableBit = 0x10, TypeUndefined = 0x10, TypeNone = 0x20, NarrowBit = 0x40, CutBit = 0x80 };
enum { FunctionScope = -1, GlobalScope = -2, NoScope = -9 };
#define TempBase (1 << 24)

/* the role of the generator (gen/modules.c): Modular - the program is made of modules (linkage "static", FIRE_MODULES=1); LibraryRole - this
 * generator makes a library module; Px - the prefix of the names a library module keeps to itself (`core_`) */
#define Modular (g->role != 0)
#define LibraryRole (g->role == 1)
#define Px (g->self ? g->self->idPx : "")
#define HelperStorage "static "
#define HelperInline "static inline "
static bool fgDebugBuild(FgGen* g) { return g->program->mode == 0; }
#define DebugBuild fgDebugBuild(g)
#define Wrapped DebugBuild
/* (stack traces: gen/trace.c) */
#define TraceOn (g->program->stackTrace != STM_Off)
#define TraceLines (g->program->stackTrace == STM_Lines)
static bool fgCheckAccess(FgGen* g) { return g->program->mode != 2; }
#define CheckAccess fgCheckAccess(g)
#define ScalarsOn (!DebugBuild && (g->program->intWidth == 32 || g->program->intWidth == 64))
#define NarrowFieldsOn (!g->usesThreads && !DebugBuild && !Modular && !g->openWorld && !g->separate && !g->dll)
/* The static types of the type checker hold (FcCompiled.typesHold): in a library as in a program. A `resume` of the program it is built into changes nothing of it - the
 * statement that threw is left, and what a declaration or a result has then is a value of its type (SPEC 7.5). */
#define TypesHold (g->program->program->typesHold)
/* The program has a `resume`, or it is open for code that may have one (linkage shared, a plugin: FgOptions.openWorld): the code goes on behind a place that threw
 * (gen/resumed.c) */
#define ResumeOn (g->program->program->usesResume && g->usesExceptions)
static const char* CString(FgGen* g, const char* s);
/* The exception of a receiver that does not live: with a `resume` it may be undefined where the code knows of an object (resumed.c StubIntoSlot) - its text then */
static const char* DeadReceiver(FgGen* g, const char* recv, const char* method, int argc) {
    return ResumeOn ? fcFmt(g->c, "missingMethod(%s, %s, %d)", recv, CString(g, method), argc) : fcFmt(g->c, "destroyedError(%s)", recv);
}
static const char* DeadHolder(FgGen* g, const char* obj) { return fcFmt(g->c, ResumeOn ? "deadHolder(%s)" : "destroyedError(%s)", obj); }
#define WrapDispatchers (g->usesActors || g->usesThreads)

/* forward declarations of what the other parts define */
/* (the modules: gen/modules.c, gen/moddispatch.c, gen/staticlinkage.c, gen/plugins.c) */
static FgModuleSpec* ModuleOf(FgGen* g, const FcRtClass* rc);
static bool IsOwnClass(FgGen* g, const FcRtClass* rc);
static bool ProtoKey(FgGen* g, const FcProto* proto, FgModuleSpec** module, const char** key);
static const char* ExportName(FgGen* g, const FgModuleSpec* module, const char* key);
static const char* ModuleBase(FgGen* g, const FgModuleSpec* m);
static FgClassInfo* ForeignClass(FgGen* g, const char* name, FcRtClass* rc);
static const char* DbgSrcOf(FgGen* g, int src);
static void NoteMadeBy(FgGen* g, const char* cls);
static const char* DemandOwnerOf(const FcChunk* chunk);
static uint32_t CurrentFlags(FgGen* g);
static void ApplyForcedFlags(FgGen* g);
static void AddLibraryNeeds(FgGen* g);
static void ReachLibraryClasses(FgGen* g);
static void KeepOwnModule(FgGen* g);
static bool KeepsPrivate(FgGen* g, const FcRtClass* rc, const char* name);
static const char* ModuleTables(FgGen* g);
static const char* ShareReflection(FgGen* g, const char* code);
static const char* LibraryBody(FgGen* g);
static const char* UnsupportedStub(FgGen* g, FgFunc* f, const char* why);
static const char* ModId(FgGen* g);
static const char* ModIdOf(FgGen* g, const FcRtClass* rc);
static bool OwnsProto(FgGen* g, const FcProto* p);
static bool ForeignPrivate(FgGen* g, const FcProto* p);
static void RegisterServedTargets(FgGen* g);
static const char* ModTArgOf(FgGen* g, const char* cls, int k);
static const char* ModIsOf(FgGen* g, const char* typeName);
static const char* ModClassScore(FgGen* g, const char* name);
static const char* ModularHelpers(FgGen* g);
static const char* ModularDescColumns(FgGen* g, const FcRtClass* rc, FcBuf* decls, int id);
static void fgBufInsert0(FcBuf* b, const char* text);
static FcList* fgClassesByName(FgGen* g);
static const char* LibraryHeadOf(FgGen* g, const char* prelude);
#define NativesOwner(g, import) (NativesOwnerSpec((g), (import)) != NULL)
static FgModuleSpec* NativesOwnerSpec(FgGen* g, const char* import);
static bool NativeIsHere(FgGen* g, const char* import);
static const char* SharedNative(FgGen* g, const char* function, int argc, bool needsList, const char* import);
static const char* SharedNativeThunks(FgGen* g);
static const char* SharedLibraryChecks(FgGen* g);
static const char* SharedLibraryCheckCalls(FgGen* g);
static const char* HostTable(FgGen* g, const char* programC);
static const char* PluginHostCode(FgGen* g);
static const char* InsertAfterRuntime(FgGen* g, const char* text, const char* insert);
static const char* RuntimeDllKey(FgGen* g, const char* head, const char* toolchainStamp);
static const char* DllHead(FgGen* g);
#define FG_SEPARATE_DIMS 16
static void UseExceptions(FgGen* g);
static void UseThreads(FgGen* g);
static int UnitId(FgGen* g, const FcU* unit);
static const char* Constant(FgGen* g, const FcConst* v);
static double fgFloatOf(const FcConst* v) { return v->f; }
static const char* CString(FgGen* g, const char* s);
static FgFunc* GetFunc(FgGen* g, FcProto* proto, FgFuncKind kind, int captureCount);
static const char* StubGoto(FgGen* g, const char* label);
static const char* StubTest(FgGen* g, const char* label);
static bool HasProperty(FgGen* g, const char* name);
static bool VisibleMember(FgGen* g, const FcRtClass* rc, const char* name, int argc);
static const char* FieldKindCheck(FgGen* g, const char* name, int kind);
static const char* ScalarValueOf(FgGen* g, int kind, int unit, const char* c);
static int RawTypeAt(FgGen* g, const FcRtClass* rc, int index);
static const char* RawRef(FgGen* g, const FcRtClass* rc, int index, const char* obj);
static const char* RawFromValue(FgGen* g, int rawType, const char* v);
typedef struct FgRawLayout { int* off; int count; } FgRawLayout;
static FgRawLayout* RawLayoutOf(FgGen* g, const FcRtClass* rc);
static bool DefinedEverywhere(FgGen* g, const char* name);
static FcList* MethodsFor(FgGen* g, const FcRtClass* rc, const char* name, int argc);
static int ArrClassId(FgGen* g, const char* text);
static bool ArrTextOfParam(const char* text);
static const char* IsANames(FgGen* g, const char* cls, const char* name, FcBuf* sb);
static const char* fgVarianceText(FgGen* g, const char* name);
static const char* LineFileLiteral(FgGen* g, int sourceIndex);
/* the C of a unit id and of an enum number in code (a library: through the tables of the program) */
static const char* UnitC(FgGen* g, int unit) { return LibraryRole && unit != 0 ? fcFmt(g->c, "fire_units_%s[%d]", g->self->id, unit) : fcFmt(g->c, "%d", unit); }
static const char* EnumC(FgGen* g, int index) { return LibraryRole && index != 0 ? fcFmt(g->c, "fire_enums_%s[%d]", g->self->id, index) : fcFmt(g->c, "%d", index); }
/* the entry of an array of a class in g_arrClasses in code (a library: from the program's table fire_arrc_M); in a static table (TArg, JsonFieldInfo) the
 * module's number stays and `arrMap` names the table (NULL: none) */
static const char* ArrClassC(FgGen* g, int id) { return LibraryRole && id != 0 ? fcFmt(g->c, "fire_arrc_%s[%d]", g->self->id, id) : fcFmt(g->c, "%d", id); }
static const char* ArrClassMap(FgGen* g, int id) { return LibraryRole && id != 0 ? fcFmt(g->c, ", fire_arrc_%s", g->self->id) : ", NULL"; }
static const char* ClassIdExpr(FgGen* g, const FgClassInfo* cls) { return cls->idText ? cls->idText : fcFmt(g->c, "%d", cls->id); }
static int EnumIndex(FgGen* g, const FcEnumType* type);
static const FcU* DemandUnit(FgGen* g, const char* demand);
static const char* AdaptUnitCall(FgGen* g, const char* value, const char* demand);
static const char* UnitDemandDisplay(FgGen* g, const char* demand);
static bool ProgramEnumKnown(FgGen* g, const char* name, const FcEnumType** type);
static FgCAbi* CAbiOf(FgGen* g, FgFunc* f);
static void NoteCReturn(FgGen* g, FgFunc* f);
static const char* CName(FgGen* g, const FgFunc* f);
static const char* CSignature(FgGen* g, FgFunc* f, FgCAbi* abi);
static const char* UndefReturnOf(const FgCAbi* abi);
static const char* CAbiWrapper(FgGen* g, FgFunc* f, FgCAbi* abi);
static const char* CExportCode(FgGen* g, FgFunc* f);
static bool NeedsModuleOf(FgGen* g, const FcProto* p);

static const char* Mangle(FgGen* g, const char* name) {
    FcBuf b = {0};
    const unsigned char* p = (const unsigned char*)name;
    fcBufStr(&b, "");
    while (*p) {
        uint16_t ch = fc8Next(&p);
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_') fcBufChar(&b, (char)ch);
        else fcBufFmt(&b, "_x%04X", ch);
    }
    return fcBufDone(g->c, &b);
}
/* the names of the helpers (with the prefix of a module) */
static const char* CallFn(FgGen* g, const char* name, int argc, const char* prefix) { return fcFmt(g->c, "%s%s%s_%d", Px, prefix, Mangle(g, name), argc); }
static const char* FieldFn(FgGen* g, const char* prefix, const char* field) { return fcFmt(g->c, "%s%s_%s", Px, prefix, Mangle(g, field)); }
static const char* IsOfFn(FgGen* g, const char* typeName) { return fcFmt(g->c, "%sisof_%s", Px, Mangle(g, typeName)); }
/* IEnumerable or IReadOnlyList: an interface an array, a buffer and a string are of (TYPING 4.8; IReadOnlyList since DECISIONS Nachtrag 21.12.2026) */
static bool fgIsEnumView(FgGen* g, const char* name) {
    const char* p = name ? fcPlainName(g->c, name) : NULL;
    return streq0(p, "IEnumerable") || streq0(p, "IReadOnlyList");
}
/* `Length` and `Count` (the same value) of a text, an array, a buffer - `length` too */
static bool fgIsLengthName(const char* name) { return streq0(name, "Length") || streq0(name, "length") || streq0(name, "Count"); }
/* the `is of` function of an array cast's element (`x!Circle[]`, `x is of Circle[]`): NULL for int, float, bool, char, string, a width (int[8]) and the
 * buffers (byte, word) - arrCastFits knows those itself */
static const char* ArrayElemIsOfFn(FgGen* g, const char* elem) {
    if (fcStartsWith(elem, "frozen ")) elem += 7;
    if (streq0(elem, "int") || streq0(elem, "float") || streq0(elem, "bool") || streq0(elem, "char") || streq0(elem, "string") || streq0(elem, "byte") || streq0(elem, "word")
        || fcStartsWith(elem, "int[") || fcStartsWith(elem, "float[")) return "NULL";
    fcSetAdd(g->isOfTypes, elem);
    return IsOfFn(g, elem);
}
static const char* TArgOfFn(FgGen* g, const char* cls, int k) { return fcFmt(g->c, "%stargOf_%s_%d", Px, Mangle(g, cls), k); }
static const char* OperatorWrapper(FgGen* g, const char* method) { return fcFmt(g->c, "%sov_%s", Px, Mangle(g, method + strlen("operator"))); }

static const char* fgNameArgcKey(FgGen* g, const char* name, int argc) { return fcFmt(g->c, "%s\x01%d", name, argc); }
static void fgAddNameArgc(FgGen* g, FcDict* set, const char* name, int argc) {
    const char* key = fgNameArgcKey(g, name, argc);
    FgNameArgc* na;
    if (fcDictHas(set, key)) return;
    na = (FgNameArgc*)fcAllocBeside(g->c, set, sizeof *na);   /* (the sets of the generation keep what they get) */
    na->name = fcStrBeside(g->c, set, name); na->argc = argc;
    fcDictPut(set, key, na);
}
static bool fgHasNameArgc(FgGen* g, FcDict* set, const char* name, int argc) { return fcDictHas(set, fgNameArgcKey(g, name, argc)); }
/* the SortedSet<(string Name, int Argc)> in its order: the name in the culture's order, then the number */
static int fgCmpNameArgc(const void* a, const void* b) {
    const FgNameArgc* x = *(const FgNameArgc* const*)a;
    const FgNameArgc* y = *(const FgNameArgc* const*)b;
    int c = fgCultureCmp(x->name, y->name);
    return c ? c : (x->argc < y->argc ? -1 : x->argc > y->argc);
}
static FcList* fgSortedNameArgc(FgGen* g, const FcDict* set) {
    FcList* l = fcListNew(g->c);
    FC_DICT_EACH(set, e) fcListAdd(g->c, l, e->value);
    if (l->count > 1) qsort(l->items, (size_t)l->count, sizeof(void*), fgCmpNameArgc);
    return l;
}

/* ---- Func ---- */
static FgFunc* fgFuncNew(FgGen* g, FcProto* proto, FcChunk* chunk, FgFuncKind kind, int index) {
    FgFunc* f;
    FcCtx* c = g->c;
    fgPermIn(g);   /* (a function lives for the whole generation) */
    f = (FgFunc*)fcAlloc(g->c, sizeof *f);
    f->proto = proto; f->chunk = chunk; f->kind = kind; f->index = index;
    f->prefix = Px;
    f->name = kind == FK_Main ? "fire_main" : fcFmt(c, "%sf%d", f->prefix, index);
    f->threadVars = fcDictNew(c, FC_KEY_STR);
    f->needsList = fcDictNew(c, FC_KEY_STR);
    f->hoists = fcListNew(c);
    f->code = "";
    f->regions = fcDictNew(c, FC_KEY_STR);
    f->finReturn = fcDictNew(c, FC_KEY_STR);
    f->finJumps = fcDictNew(c, FC_KEY_STR);
    f->guardAddr = fcDictNew(c, FC_KEY_STR);
    f->targets = fcDictNew(c, FC_KEY_STR);
    f->scalars = fcDictNew(c, FC_KEY_STR);
    fgPermOut(g);
    return f;
}
/* The file has the text of the function: it goes (nothing reads it again) */
static void FgFuncTextDone(FgFunc* f) {
    free(f->codeOwned);
    f->codeOwned = NULL;
    f->code = f->codeArgs = "";
}
static bool fgIsTop(const FgFunc* f) { return f->kind == FK_Main || f->kind == FK_FireBody; }
static bool fgHasSelf(const FgFunc* f) { return f->kind == FK_Method || f->kind == FK_Ctor || f->kind == FK_Init || f->kind == FK_Dtor; }
/* the instance the running call belongs to besides its scopes - what `try take x`, `try x.Take...` and `try delete x` take as the caller's (SPEC 2.2): `this`,
 * in a lambda what it is bound to with `on` (undefined without it) */
static const char* fgCallerInstance(const FgFunc* f) { return fgHasSelf(f) || f->kind == FK_Lambda ? "self" : "Undef()"; }
static int fgParamCount(const FgFunc* f) { return f->kind == FK_FireBody ? 0 : f->proto ? f->proto->paramCount : 0; }
static int fgThreadArgs(const FgFunc* f) { return f->kind == FK_FireBody ? f->proto->paramCount - f->globalSlotCount : 0; }
static int fgParamLike(const FgFunc* f) { return fgParamCount(f) + f->captureCount; }
static int fgFinSignature(FgGen* g, const FgFunc* f) {
    int n = fcDictCount(f->finReturn);
    (void)g;
    FC_DICT_EACH(f->finJumps, e) n += fcDictCount((FcDict*)e->value);
    return n;
}
/* ParamNames */
static FcList* fgParamNames(FgGen* g, const FgFunc* f) {
    FcList* l = fcListNew(g->c);
    int i;
    if (fgHasSelf(f)) fcListAdd(g->c, l, (void*)"self");
    else if (f->kind == FK_Lambda) fcListAdd(g->c, l, (void*)"lam");
    for (i = 0; i < fgParamCount(f); i++) fcListAdd(g->c, l, (void*)fcFmt(g->c, "P%d", i));
    return l;
}
/* SignatureOf(name, suffixOf) */
typedef const char* (*FgSuffixFn)(void* ctx, const char* param);
static const char* fgSignatureOfFn(FgGen* g, const FgFunc* f, const char* name, FgSuffixFn suffixOf, void* ctx) {
    FcBuf b = {0};
    FcList* ps;
    int i;
    if (f->kind == FK_Main) return fcFmt(g->c, "static void %s(void)", streq0(name, f->name) ? "fire_main" : name);
    if (f->kind == FK_FireBody) return fcFmt(g->c, "static void %s(const Value* args)", name);
    ps = fgParamNames(g, f);
    fcBufFmt(&b, "%s%sValue %s(", f->hasCallTArgs ? "FIRE_MAYBE_UNUSED " : "", f->exportName && streq0(name, f->name) ? "" : "static ", name);
    if (ps->count == 0) fcBufStr(&b, "void");
    for (i = 0; i < ps->count; i++) {
        const char* p = (const char*)ps->items[i];
        if (i) fcBufStr(&b, ", ");
        fcBufFmt(&b, "Value %s%s", p, suffixOf ? suffixOf(ctx, p) : "");
    }
    fcBufChar(&b, ')');
    return fcBufDone(g->c, &b);
}
static const char* fgSuffixConst(void* ctx, const char* param) { (void)param; return (const char*)ctx; }
static const char* fgSignatureOf(FgGen* g, const FgFunc* f, const char* name, const char* suffix) { return fgSignatureOfFn(g, f, name, fgSuffixConst, (void*)suffix); }
static const char* fgSignature(FgGen* g, const FgFunc* f) { return fgSignatureOf(g, f, f->name, ""); }
static const char* fgThunkSignature(FgGen* g, const FgFunc* f) { return fcFmt(g->c, "static Value %s_t(Value lam, const Value* a)", f->name); }

/* ---- the classes ---- */
static FcRtClass* fgClassOf(FgGen* g, const char* name) { return (FcRtClass*)fcDictGet(g->program->program->classes, name); }
static FcRtClass* FindClass(FgGen* g, const char* name) {
    FcRtClass* rc = fgClassOf(g, name);
    if (!rc) FG_NOTSUP("unknown class '%s'", name);
    return rc;
}
static int fgFieldIndexOf(FgGen* g, const FcRtClass* rc, const char* name) { void* v; return fcDictTry(FG_INDEX(rc), name, &v) ? FC_VALI(v) - 1 : -1; }
static bool fgHasField(FgGen* g, const FcRtClass* rc, const char* name) { return fcDictHas(FG_INDEX(rc), name); }

/* What the operator wrapper does when the left operand is not an object with that overload: the built-in operation. */
static const char* OperatorFallback(const char* m) {
    static const char* const t[][2] = {
        {"operator+", "addR(a, b, list)"}, {"operator-", "sub(a, b)"}, {"operator*", "mul(a, b)"}, {"operator/", "divide(a, b)"}, {"operator%", "modulo(a, b)"},
        {"operator^", "power(a, b)"}, {"operator&", "bitAnd(a, b)"}, {"operator|", "bitOr(a, b)"}, {"operator#", "bitXor(a, b)"}, {"operator<<", "shl(a, b)"}, {"operator>>", "shr(a, b)"}, {"operator>>>", "ushr(a, b)"},
        {"operator==", "opEqV(a, b)"}, {"operator!=", "opNeV(a, b)"}, {"operator<", "Bool(lt(a, b))"}, {"operator<=", "Bool(le(a, b))"},
        {"operator>", "Bool(gt(a, b))"}, {"operator>=", "Bool(ge(a, b))"},
    };
    size_t i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) if (strcmp(t[i][0], m) == 0) return t[i][1];
    return NULL;
}

/* UseOperator: does the program overload this operator in some class? Then the operation goes through the wrapper (and the dispatcher of the method). A program that
 * can load a plugin, and a plugin, ask in every case: the class with the operator may be in another module. */
static bool UseOperator(FgGen* g, const char* method) {
    int i;
    bool any = false;
    if (!LibraryRole && !g->openWorld && !g->plugin) {
        for (i = 0; i < g->classList->count && !any; i++) if (FG_FIND(((FgClassInfo*)g->classList->items[i])->rc, method, 1).proto) any = true;
        if (!any) return false;
    }
    fcSetAdd(g->operators, method);
    fgAddNameArgc(g, g->dispatchers, method, 1);
    return true;
}

/* DisplayLibraries: what fire's own display links on a target */
static FcList* DisplayLibraries(FgGen* g, const FgTarget* target) {
    FcList* l = fcListNew(g->c);
    if (streq0(target->platform, "windows")) { fcListAdd(g->c, l, (void*)"user32"); fcListAdd(g->c, l, (void*)"gdi32"); }
    else if (streq0(target->name, "macos")) { fcListAdd(g->c, l, (void*)"framework:Cocoa"); fcListAdd(g->c, l, (void*)"framework:QuartzCore"); fcListAdd(g->c, l, (void*)"framework:GameController"); }
    else { fcListAdd(g->c, l, (void*)"dl"); fcListAdd(g->c, l, (void*)"pthread"); }
    return l;
}

/* The number of an enum in the generated table (1-based). */
static int EnumIndex(FgGen* g, const FcEnumType* type) {
    int i;
    for (i = 0; i < g->enumList->count; i++) if (g->enumList->items[i] == type) return i + 1;
    fgNewEntry(g, FGT_Enums, type->name);
    fcListAdd(g->c, g->enumList, (void*)type);
    return g->enumList->count;
}
/* whether a name means the enum: the name, or the plain name of a qualified one */
static bool fgEnumMatches(const FcEnumType* e, const char* typeName) {
    const char* dot;
    if (streq0(e->name, typeName)) return true;
    dot = strrchr(e->name, '.');
    return dot && streq0(dot + 1, typeName) && !strchr(typeName, '.');
}
static bool fgIsInterfaceName(FgGen* g, const char* name);
/* The number of the enum a type name means (0: no enum of the program). The enum of just this name; a class or an interface of the name (the bytecode has the
 * full names) goes before an enum `App.Name` of some namespace */
static int EnumIndexNamed(FgGen* g, const char* typeName) {
    int i;
    for (i = 0; i < g->enumList->count; i++) if (streq0(((const FcEnumType*)g->enumList->items[i])->name, typeName)) return i + 1;
    if (fgClassOf(g, typeName) != NULL || fgIsInterfaceName(g, typeName)) return 0;
    for (i = 0; i < g->enumList->count; i++) if (fgEnumMatches((const FcEnumType*)g->enumList->items[i], typeName)) return i + 1;
    return 0;
}

/* `Class.Method` to a function (for error messages), otherwise "a lambda or a function of the script" */
static const char* Describe(FgGen* g, const FcProto* proto) {
    FC_DICT_EACH(g->program->program->classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        FC_DICT_EACH(rc->methods, m) {
            FcList* l = (FcList*)m->value;
            int i;
            for (i = 0; i < l->count; i++) if (l->items[i] == proto) return fcFmt(g->c, "'%s.%s'", rc->name, (const char*)m->key);
        }
    }
    return "a lambda or a function of the script";
}

/* ---- the static types ---- */
static int TypeOf(int kind, int unit) { return kind == KindUnknown ? TypeUnknown : kind | (kind == KindBool ? 0 : unit) << 8; }
static int KindOfType(int type) { return (type & (NullableBit | TypeNone)) != 0 ? KindUnknown : (type & 0x0F); }
static int BaseKindOfType(int type) { return type & 0x0F; }
static bool IsNullable(int type) { return (type & NullableBit) != 0; }
static int UnitOfType(int type) { return type >> 8; }
static int ArrElemKind(int elem) {
    switch (elem) {
        case AE_I8: case AE_I16: case AE_I32: case AE_I64: case AE_W64: return KindInt;
        case AE_F8: case AE_F16: case AE_F32: case AE_F64: return KindFloat;
        case AE_Bool: return KindBool;
        default: return KindUnknown;
    }
}
/* The elements keep a width beyond the program's `int` (`int[64] a[]`, with 16 bits `int[32] a[]` too): no scalar of the program's width holds one */
static bool ArrElemWide(const FgGen* g, int elem) { return elem == AE_W64 || (elem == AE_I32 && g->program->intWidth == 16); }
static int ArrElemBits(int elem) { return elem == AE_I8 ? 8 : elem == AE_I16 ? 16 : elem == AE_I32 ? 32 : 64; }
static const char* ArrElemCType(int elem) {
    switch (elem) {
        case AE_I8: return "int8_t"; case AE_I16: return "int16_t"; case AE_I32: return "int32_t"; case AE_I64: return "FireInt"; case AE_W64: return "int64_t";
        case AE_F8: case AE_F16: case AE_F32: return "float"; case AE_F64: return "Real"; case AE_Bool: return "uint8_t"; default: return "uint16_t";
    }
}
static bool IsPlainType(int type) {
    int k = BaseKindOfType(type);
    return type == TypeNone || type == TypeUndefined || k == KindInt || k == KindFloat || k == KindBool || k == KindWord || k == KindChar || k == KindEnum;
}

/* the tag (TypeTag) of a declared kind, its bits */
static int fgDkTagOf(int declared) { return (declared & 0x1F) - 1; }
static bool fgDkIsNonNull(int declared) { return (declared & DK_NonNullBit) != 0; }
static bool fgDkIsUnitless(int declared) { return (declared & DK_UnitlessBit) != 0; }
static bool fgDkKeepsWidth(int declared) { return (declared & DK_KeepsWidthBit) != 0; }
static bool fgDkIsString(int declared) { return (declared & 0x1F) == DK_StringKind; }

static int ObjTypeNamed(FgGen* g, const char* name) {
    void* v;
    int index;
    if (fcDictTry(g->objTypeIndex, name, &v)) index = FC_VALI(v) - 1;
    else { index = g->objTypeNames->count; fcListAdd(g->c, g->objTypeNames, (void*)name); fcDictPut(g->objTypeIndex, name, FC_IVAL(index + 1)); }
    return TypeOf(KindObj, index);
}
static int EnumType(FgGen* g, const char* name) { return (ObjTypeNamed(g, name) & ~0x0F) | KindEnum; }
static int ObjType(FgGen* g, const FcRtClass* rc) { return ObjTypeNamed(g, rc->name); }
/* The index of an object type is its class (or interface) in bits 0-15; bits 16-22 may name constant type arguments the object certainly has, and then it is an object
 * of exactly that class, no derived one (ExactObjType: `new List<int>()`). Every use of the class masks them out; JoinTypes drops them where two paths differ. */
#define ObjIndexMask 0xFFFF
#define ExactShift 24
#define ExactMask (0x7F << ExactShift)
static FcRtClass* ObjClass(FgGen* g, int type) { return FindClass(g, (const char*)g->objTypeNames->items[UnitOfType(type) & ObjIndexMask]); }
/* ExactObjType: the type "an object of exactly `rc` whose type arguments are `targs`" (the text of SetTypeArgs, constant); the plain ObjType when there is no room */
static int ExactObjType(FgGen* g, const FcRtClass* rc, const char* targs) {
    int base = ObjType(g, rc), i;
    if (UnitOfType(base) > ObjIndexMask || !targs) return base;
    for (i = 0; i < g->exactTArgs->count && strcmp((const char*)g->exactTArgs->items[i], targs) != 0; i++) {}
    if (i == g->exactTArgs->count) { if (i >= 127) return base; fcListAdd(g->c, g->exactTArgs, (void*)targs); }
    return base | (i + 1) << ExactShift;
}
/* The constant type arguments of an exact object type (ExactObjType), NULL for every other type */
static const char* ExactTArgsOf(FgGen* g, int type) {
    int e;
    if (BaseKindOfType(type) != KindObj || (type & TypeNone) != 0) return NULL;
    e = (type & ExactMask) >> ExactShift;
    return e > 0 ? (const char*)g->exactTArgs->items[e - 1] : NULL;
}
/* The interface of a type "an object of a class that implements this interface", NULL for any other type. */
static const char* InterfaceOfType(FgGen* g, int type) {
    const char* name;
    if (BaseKindOfType(type) != KindObj || (type & TypeNone) != 0) return NULL;
    name = (const char*)g->objTypeNames->items[UnitOfType(type) & ObjIndexMask];
    return !fcDictHas(g->program->program->classes, name) ? name : NULL;
}
/* InterfaceType: the type of a value that passed the check of a declaration with only this interface; -1: none */
static int InterfaceType(FgGen* g, const char* spec) {
    FgSpec* s = FG_SPEC(spec);
    const char* name = fgSpecSingleName(s);
    bool implemented = false;
    if (s->typeParamIndex >= 0 || !name || fcDictHas(g->program->program->classes, name) || fgIsEnumView(g, name)) return -1;
    FC_DICT_EACH(g->program->program->classes, e) if (fcListHasStr(((FcRtClass*)e->value)->interfaces, name)) { implemented = true; break; }
    return implemented ? ObjTypeNamed(g, name) | NullableBit : -1;
}
/* Is the class, a base class of it or an interface of it called `name`? (what a typed `catch` matches) */
static bool ClassIs(const FcRtClass* rc, const char* name) {
    for (; rc; rc = rc->base) if (streq0(rc->name, name) || fcListHasStr(rc->interfaces, name)) return true;
    return false;
}
/* The classes of the program (that are created) an object of type `rc` can be: rc and the classes derived from it. */
static FcList* InstancesOf(FgGen* g, const FcRtClass* rc) {
    FcList* l;
    void* known;
    int i;
    if (g->instancesAt != g->classList->count) { fcDictClear(g->instances); g->instancesAt = g->classList->count; }   /* (classes only come) */
    if (fcDictTry(g->instances, rc, &known)) return fcListCopy(g->c, (FcList*)known);
    fgPermIn(g);
    l = fcListNew(g->c);
    for (i = 0; i < g->classList->count; i++) { FgClassInfo* ci = (FgClassInfo*)g->classList->items[i]; if (ClassIs(ci->rc, rc->name)) fcListAdd(g->c, l, ci); }
    fcDictPut(g->instances, rc, l);
    fgPermOut(g);
    return fcListCopy(g->c, l);
}

static bool VarRef(FgGen* g, const char* key) { return fcDictHas(g->varRef, key); }
static void MarkVarRef(FgGen* g, const char* key) {
    if (VarRef(g, key)) return;
    fcDictPut(g->varRef, fcStr(g->c, key), (void*)1);
    g->version++;
}
/* Key of a variable in _varRef: parameters and block locals belong to one function, globals and statics are shared. */
/* (the key is for lookups - MarkVarRef and JoinVarType copy a key they keep - so it lives as long as the chunk, FG_TMP) */
static const char* VarKey(FgGen* g, const FgFunc* f, const char* name) { return name[0] == 'G' || fcStartsWith(name, "SF") ? name : fcFmt(FG_TMP, "%s:%s", f->name, name); }

/* Where two types meet: the same type, a type and `undefined` (nullable), else unknown. */
static int JoinTypes(int a, int b) {
    int narrow;
    if (a == b) return a;
    if (a == TypeNone) return b;
    if (b == TypeNone) return a;
    narrow = a & b & (NarrowBit | CutBit);
    /* (an int of the program and one that may be undefined besides - CutBit: together an int of the program or undefined) */
    if (narrow == 0 && (a & (NarrowBit | CutBit)) != 0 && (b & (NarrowBit | CutBit)) != 0 && ((a | b) & NullableBit) != 0) narrow = CutBit;
    a &= ~(NarrowBit | CutBit); b &= ~(NarrowBit | CutBit);
    /* (two objects of the same class whose exact type arguments differ, or one of them is not exact: an object of the class - ExactObjType) */
    if (BaseKindOfType(a) == KindObj && BaseKindOfType(b) == KindObj && ((a | b) & TypeNone) == 0 && ((a ^ b) & ~(ExactMask | NullableBit)) == 0) { a &= ~ExactMask; b &= ~ExactMask; }
    if (a == b) return a | narrow;
    if (a == TypeUnknown || b == TypeUnknown) return TypeUnknown;
    if (a == TypeUndefined) return b | NullableBit;
    if (b == TypeUndefined) return a | NullableBit;
    return (a | NullableBit) == (b | NullableBit) ? a | NullableBit | narrow : TypeUnknown;
}
static const FcU* UnitById(FgGen* g, int id) { return id == 0 ? FC_UNITLESS : (const FcU*)g->units->items[id]; }
static bool fgVarTypeTry(FgGen* g, const char* key, int* type) { void* v; if (!fcDictTry(g->varType, key, &v)) return false; *type = FC_VALI(v); return true; }
static void JoinVarType(FgGen* g, const char* key, int type) {
    int old, joined;
    bool had;
    if (type == TypeNone) return;
    had = fgVarTypeTry(g, key, &old);
    joined = had ? JoinTypes(old, type) : type;
    if (had && joined == old) return;
    if (had) *fcDictRef(g->varType, key) = FC_IVAL(joined);
    else fcDictPut(g->varType, fcStr(g->c, key), FC_IVAL(joined));
    g->version++;
}

/* The unit a demand certainly leaves a number in; -1 when it leaves the unit open (`any`, `any m`). */
static int DemandedUnitId(FgGen* g, const char* demand) {
    const char* unit = fgTrimStart(demand, '#');
    if (streq0(unit, "any") || fcStartsWith(unit, "any ")) return -1;
    return UnitId(g, DemandUnit(g, unit));
}

/* ---- specialisations of generic methods ---- */
/* SpecKind: the kind and unit a value of a type argument certainly has; false when its unit is open or it is no number */
static bool SpecKind(FgGen* g, const char* typeArg, int* kind, int* unit) {
    const char* nk;
    const char* nd;
    const char* demand;
    if (typeArg[0] == '!') typeArg++;   /* (`defined int`: an int) */
    if (streq0(typeArg, "bool")) { *kind = KindBool; *unit = 0; return true; }
    if (!fgNumberDemand(g->c, typeArg, &nk, &nd)) return false;
    { int bits = 0; if (fgNumberWidth(typeArg, &bits, NULL, NULL) && bits) return false; }   /* (a width: the check of the type argument stays, no copy typed by the kind alone) */
    demand = fgTrimStart(nd, '#');
    if (streq0(demand, "any") || fcStartsWith(demand, "any ")) return false;
    *kind = streq0(nk, "int") ? KindInt : KindFloat;
    *unit = UnitId(g, DemandUnit(g, demand));
    return true;
}
/* A value that is a number of this kind in this unit (or a bool). */
static const char* KindTest(FgGen* g, const char* value, int kind, int unit) {
    return kind == KindBool ? fcFmt(g->c, "%s.kind == K_Bool", value) : fcFmt(g->c, "%s.kind == %s && %s.unit == %s%s", value, kind == KindInt ? "K_Int" : "K_Float", value, UnitC(g, unit), kind == KindInt ? fcFmt(g->c, " && %s.reserved == 0", value) : "");
}

/* The parameters of a generic method that a copy for these type arguments types; NULL when there is none. */
static FcList* SpecParamsFor(FgGen* g, const FcProto* proto, const char* owner, FcList* parts) {
    FcList* specParams = fcListNew(g->c);
    FgCode code = fgDecodedOf(g, proto->chunk);
    int i;
    for (i = 0; i < code.n; i++) {
        FgInstr* c = &code.p[i];
        FgSpec* spec;
        int kind, unit;
        if (c->op != OP_GuardLocalType) continue;
        spec = FG_SPEC(fgConstStr(proto->chunk, c->a[1]));
        if (spec->typeParamIndex < 0 || !streq0(spec->typeParamClass, owner) || spec->typeParamIndex >= parts->count) continue;
        if (SpecKind(g, (const char*)parts->items[spec->typeParamIndex], &kind, &unit)) {
            FgSpecParam* p = (FgSpecParam*)fcAlloc(g->c, sizeof *p);
            p->slot = c->a[0]; p->kind = kind; p->unit = unit;
            fcListAdd(g->c, specParams, p);
        }
    }
    return specParams->count == 0 ? NULL : specParams;
}

/* The copy of a generic method for one set of type arguments (`key`: "m:" + those of the method, "c:Class:" + those of a class). */
static FgFunc* SpecFunc(FgGen* g, FgFunc* generic, const char* key, const char* methodTArgs, FcList* specParams) {
    const char* k = fcFmt(g->c, "%p\x01%s", (void*)generic->proto, key);
    FgFunc* spec = (FgFunc*)fcDictGet(g->specFuncs, k);
    if (spec) return spec;
    fgPermIn(g);
    spec = fgFuncNew(g, generic->proto, generic->chunk, generic->kind, g->funcs->count);
    spec->specTArgs = methodTArgs ? fcStr(g->c, methodTArgs) : NULL;
    if (specParams) {
        int i;
        spec->specParams = fcListNew(g->c);
        for (i = 0; i < specParams->count; i++) {
            FgSpecParam* p = (FgSpecParam*)fcAlloc(g->c, sizeof *p);
            *p = *(const FgSpecParam*)specParams->items[i];
            fcListAdd(g->c, spec->specParams, p);
        }
    }
    fcListAdd(g->c, g->funcs, spec);
    fcDictPut(g->specFuncs, k, spec);
    g->version++;
    fgPermOut(g);
    return spec;
}

/* The text of the SetTypeArgs (for a call) right before a call instruction (a CopyArgs may stand between them), or NULL. */
static const char* CallTArgsText(FgFunc* f, const FgInstr* ins) {
    int i = f->indexOf[ins->addr] - 2;
    if (i >= 0 && f->decoded.p[i].op == OP_CopyArgs) i--;
    return i >= 0 && f->decoded.p[i].op == OP_SetTypeArgs && f->decoded.p[i].a[1] != 0 ? fgConstStr(f->chunk, f->decoded.p[i].a[0]) : NULL;
}

/* Specialize: the hybrid of generics - a call of a generic method whose type arguments are constant goes to a copy of it. */
typedef const char* (*FgSlotFn)(void* ctx, int k);
typedef int (*FgSlotTypeFn)(void* ctx, int k);
static FgFunc* Specialize(FgGen* g, FgFunc* f, const FgInstr* ins, FgFunc* generic, int firstArg, int argc, FgSlotFn slot, FgSlotTypeFn slotType, void* ctx, const char** condition) {
    const char* text;
    FcList* specParams;
    FgFunc* spec;
    FcBuf b = {0};
    int i, n = 0;
    *condition = NULL;
    if (generic->external || !generic->proto || !(text = CallTArgsText(f, ins)) || strchr(text, '$')) return generic;
    specParams = SpecParamsFor(g, generic->proto, "", fgSplit(g->c, text, '|'));
    if (!specParams) return generic;
    for (i = 0; i < specParams->count; i++) if (((FgSpecParam*)specParams->items[i])->slot >= argc) return generic;   /* (a default value: its kind is not known here) */
    spec = SpecFunc(g, generic, fcFmt(g->c, "m:%s", text), text, specParams);
    for (i = 0; i < specParams->count; i++) {
        FgSpecParam* p = (FgSpecParam*)specParams->items[i];
        if ((slotType(ctx, firstArg + p->slot) & ~(NarrowBit | CutBit)) != TypeOf(p->kind, p->unit)) {
            if (n++) fcBufStr(&b, " && ");
            fcBufStr(&b, KindTest(g, slot(ctx, firstArg + p->slot), p->kind, p->unit));
        }
    }
    *condition = n == 0 ? NULL : fcBufDone(g->c, &b);
    if (n == 0) fcBufFree(&b);
    return spec;
}

/* ---- copies for numbers (docs/spec/NATIVE_BACKEND.md, "Kopien für Zahlen") ----
 * A parameter without a type (`func (a, b)`, `f(x)`) or of a type parameter of the class (`Add(T value)` of a List<any>) is a Value of any kind: the body
 * retains it, asks for its kind, keeps scope lists for what may become of it. A call whose argument is certainly a plain number (or a bool) goes to a copy of the
 * function in which that parameter has this type: `value is of int` is a constant there, the branch for the other kinds is not generated (FgFlow.topConst).
 * The copy is the same bytecode, so it behaves the same; it is only made for small functions, and only a few per function. */
#define NumberCopyMaxCode 700
#define NumberCopiesPerFunction 3
#define NumberCopiesPerProgram 200
/* The type a parameter has in a copy when the argument has the type `type`; 0: it stays a Value */
static int NumberCopyType(int type) {
    if ((type & (TypeNone | NullableBit)) != 0) return 0;
    switch (BaseKindOfType(type)) {
        case KindInt: return (type & NarrowBit) != 0 ? TypeOf(KindInt, type >> 8) | NarrowBit : 0;
        case KindFloat: return TypeOf(KindFloat, type >> 8);
        case KindBool: return TypeOf(KindBool, 0);
        default: return 0;
    }
}
/* Does a number of this type pass the check of a declared parameter (`int a`) as it is? */
static bool NumberFitsGuard(const FgFunc* f, const FgInstr* guard, int type) {
    int declared = ((((guard->a[1] & 0x7F) + 1) | (guard->a[1] & DK_UnitlessBit)) & 0xFF), tag = fgDkTagOf(declared);
    const char* demand = guard->a[3] == 0xFFFF ? "" : fgTrimStart(fgConstStr(f->chunk, guard->a[3]), '#');
    if (fgDkKeepsWidth(declared)) return false;
    if (BaseKindOfType(type) == KindBool) return tag == TAG_Bool;
    if (tag != (BaseKindOfType(type) == KindInt ? TAG_Int : TAG_Float)) return false;
    return (type >> 8) == 0 ? !*demand || streq0(demand, "unitless") || streq0(demand, "any") : !fgDkIsUnitless(declared) && streq0(demand, "any");
}
/* (a function of another module has none: only its exported name is known here; a copy is `static` in its module, whatever the function is) */
static bool NumberCopyable(FgGen* g, const FgFunc* f) {
    FgCode code;
    int i;
    if (!ScalarsOn || Wrapped || g->program->optimize != 0 || !f->proto || f->external || f->specParams || f->specTArgs
        || !(f->kind == FK_Method || f->kind == FK_Static || f->kind == FK_Lambda) || f->chunk->handlers->count > 0 || f->chunk->len > NumberCopyMaxCode) return false;
    code = fgDecodedOf(g, f->chunk);
    for (i = 0; i < code.n; i++) if (code.p[i].op == OP_TakeCallTypeArgs) return false;
    return true;
}
/* The copy of `f` for arguments of these static types; NULL: none. `*owner`, `*place`: the type parameter of the class that must be `any` (no type argument) in the
 * object the method is called on - the copy does not check the argument against it; *owner NULL: none. */
static FgFunc* NumberCopy(FgGen* g, FgFunc* f, const int* argTypes, int argc, const char** owner, int* place) {
    FcList* params;
    FcBuf key = {0};
    const char* k;
    FgFunc* copy;
    FgCode code;
    void* v;
    int i, n;
    *owner = NULL; *place = 0;
    if (argc == 0 || argc > 16 || !NumberCopyable(g, f) || argc != f->proto->paramCount) return NULL;
    code = fgDecodedOf(g, f->chunk);
    params = fcListNew(g->c);
    for (i = 0; i < argc; i++) {
        int type = NumberCopyType(argTypes[i]);
        bool takes = type != 0 && ((f->proto->refMask >> i) & 1) == 0;
        FgSpecParam* p;
        for (n = 0; takes && n < code.n; n++) {
            const FgInstr* c = &code.p[n];
            if (c->op == OP_GuardLocal && c->a[0] == i) takes = NumberFitsGuard(f, c, type);
            else if (c->op == OP_RequireRefParam && c->a[0] == i) takes = false;
            else if (c->op == OP_GuardLocalType && c->a[0] == i) {
                FgSpec* spec = FG_SPEC(fgConstStr(f->chunk, c->a[1]));
                takes = spec->typeParamIndex >= 0 && spec->altCount == 0 && !spec->typeArgs && spec->typeParamClass && spec->typeParamClass[0] && spec->typeParamClass[0] != '$'
                    && fgHasSelf(f) && (!*owner || (streq0(*owner, spec->typeParamClass) && *place == spec->typeParamIndex));
                if (takes) { *owner = spec->typeParamClass; *place = spec->typeParamIndex; }
            }
        }
        if (!takes) continue;
        p = (FgSpecParam*)fcAlloc(g->c, sizeof *p);
        p->slot = i; p->kind = BaseKindOfType(type); p->unit = type >> 8; p->bits = type & NarrowBit;
        fcListAdd(g->c, params, p);
        fcBufFmt(&key, "%s%d:%d:%d", key.len ? "," : "n:", i, p->kind, p->unit);
    }
    if (params->count == 0) { fcBufFree(&key); return NULL; }
    k = fcBufDone(g->c, &key);
    if ((copy = (FgFunc*)fcDictGet(g->specFuncs, fcFmt(g->c, "%p\x01%s", (void*)f->proto, k))) != NULL) return copy;
    n = fcDictTry(g->numberCopies, f->proto, &v) ? FC_VALI(v) : 0;
    if (n >= NumberCopiesPerFunction || g->numberCopyCount >= NumberCopiesPerProgram) return NULL;
    fcDictPut(g->numberCopies, f->proto, FC_IVAL(n + 1));
    g->numberCopyCount++;
    copy = SpecFunc(g, f, k, NULL, params);
    copy->numberCopy = true;
    copy->captureCount = f->captureCount;
    return copy;
}
/* A place that calls a copy. A small copy with one place or two becomes part of its caller (NumberCopyInline): the C compiler takes what runs once - the main
 * program - as not worth it, though the loops of a program are often there. */
static void NoteCopyCall(FgGen* g, FgFunc* copy, FgFunc* caller, int addr) {
    const char* key = fcFmt(&g->tmp, "%s@%s:%d", copy->name, caller->name, addr);
    if (fcDictHas(g->copyCallSeen, key)) return;
    fcSetAdd(g->copyCallSeen, fcStr(g->c, key));
    copy->copyCalls++;
    if (caller->numberCopy) copy->copyInCopy = caller->callsCopy = true;
    g->version++;
}
static bool NumberCopyInline(const FgFunc* f) { return f->numberCopy && !(f->copyInCopy && f->callsCopy) && f->copyCalls > 0 && f->copyCalls <= (f->chunk->len <= 200 ? 2 : 1); }
/* The parameter `slot` of a copy: its entry, NULL for one that is a Value */
static const FgSpecParam* SpecParamOf(const FgFunc* f, int slot) {
    int i;
    for (i = 0; f->specParams && i < f->specParams->count; i++) if (((const FgSpecParam*)f->specParams->items[i])->slot == slot) return (const FgSpecParam*)f->specParams->items[i];
    return NULL;
}

/* the class and the place of the type parameter of a field `T items[]` */
static bool ArrayOfParamParts(FgGen* g, const FcRtClass* rc, const char* name, const char** cls, int* k);
static FcList* KnownSelfTypeArgs(FgGen* g, FgFunc* f, const char* owner);
static bool fgFieldAddressTaken(FgGen* g, const char* name) { return fcDictHas(g->fieldAddressTaken, name); }
/* the checks of `*p = v` (cppgenerator2.c) */
static const char* PointedCheckFn(FgGen* g, const char* spec, const char* what);
static const char* FieldPutHelper(FgGen* g, const char* name);
static const char* FieldPutPrototype(FgGen* g, const char* name);
static void PointedChecks(FgGen* g, FcBuf* sb, bool bodies);

/* A library: a private field, in which every module that stores a value keeps to its declaration. One of a derived class cannot reach it, a `ref` takes only a variable of
 * its own type, and what goes through a pointer of `unsafe` goes in by the setter of the field (FieldPutHelper). */
static bool PrivateField(FgGen* g, const FcRtClass* rc, const char* name) {
    const FcFieldInfo* info = rc ? fgFindField(rc, name) : NULL;
    return info && !info->isStatic && info->access == ACC_Private;
}

/* SpecArrayOfParamType: a field `T items[]` of `this` in code for known type arguments of the class; -1 otherwise */
static int SpecArrayOfParamType(FgGen* g, FgFunc* f, const FcRtClass* rc, const char* field) {
    const char* owner = f->proto && f->proto->specOwner ? f->proto->specOwner : f->specClassOwner;
    FcList* args = f->proto && f->proto->specArgs ? f->proto->specArgs : f->specClassArgs;
    const char* ofCls;
    int ofK, code;
    if (!owner || !args || (LibraryRole && !PrivateField(g, rc, field)) || HasProperty(g, field) || fgFieldAddressTaken(g, field)) return -1;
    if (!ArrayOfParamParts(g, rc, field, &ofCls, &ofK)) return -1;
    if (!streq0(ofCls, owner)) args = KnownSelfTypeArgs(g, f, ofCls);
    if (!args || ofK >= args->count) return -1;
    if ((code = fgTypedElementOf((const char*)args->items[ofK])) == 0) return -1;
    return TypeOf(KindArr, code & 0xFF) | NullableBit;
}

/* SpecFieldType: a field of `this` read in a copy for the type arguments of a class; -1 otherwise */
static int SpecFieldType(FgGen* g, FgFunc* f, const FgInstr* ins, const char* field) {
    int i = f->indexOf[ins->addr] - 2, arrayType, kind, unit;
    const char* required;
    FgSpec* spec;
    FcRtClass* rc = f->chunk->ownerClass;
    if (i < 0 || f->decoded.p[i].op != OP_LoadThis) return -1;
    if (rc && (arrayType = SpecArrayOfParamType(g, f, rc, field)) >= 0) return arrayType;
    {   /* (a field `T items[]` whose T is open: an array or undefined, its elements of any kind - KindArr without an element) */
        const char* ofCls;
        int ofK;
        if (rc && ScalarsOn && (!LibraryRole || PrivateField(g, rc, field)) && !HasProperty(g, field) && !fgFieldAddressTaken(g, field) && ArrayOfParamParts(g, rc, field, &ofCls, &ofK) && !streq0(ofCls, "$array")) return TypeOf(KindArr, 0) | NullableBit;
    }
    if (!f->specClassOwner || !f->specClassArgs || !rc) return -1;
    if (!(required = fgFieldRequiredType(rc, field))) return -1;
    spec = FG_SPEC(required);
    if (spec->typeParamIndex < 0 || !streq0(spec->typeParamClass, f->specClassOwner) || spec->typeParamIndex >= f->specClassArgs->count
        || !SpecKind(g, (const char*)f->specClassArgs->items[spec->typeParamIndex], &kind, &unit)) return -1;
    return TypeOf(kind, unit) | NullableBit;
}

/* The type arguments the program uses with constants */
static void AddTArgText(FgGen* g, FcDict* into, const char* key, const char* text) {
    FcList* parts;
    FcDict* set;
    int i, kind, unit;
    bool any = false;
    if (strchr(text, '$')) return;
    parts = fgSplit(g->c, text, '|');
    for (i = 0; i < parts->count && !any; i++) if (SpecKind(g, (const char*)parts->items[i], &kind, &unit)) any = true;
    if (!any) return;
    if (!(set = (FcDict*)fcDictGet(into, key))) { set = FG_PERM(FcDict*, fcDictNew(g->c, FC_KEY_STR)); fcDictPut(into, fcStr(g->c, key), set); }
    if (fcSetAdd(set, fcStr(g->c, text))) g->version++;
}
/* The constant type arguments of a class instantiation, and those it gives its base classes. */
static void AddClassTArgs(FgGen* g, const char* className, const char* text) {
    FcRtClass* rc;
    FcList* args;
    FcList* given;
    FcList* out;
    int i;
    AddTArgText(g, g->classTArgTexts, className, text);
    if (!(rc = fgClassOf(g, className)) || !rc->base || !(given = rc->baseTypeArgs)) return;
    args = fgSplit(g->c, text, '|');
    out = fcListNew(g->c);
    for (i = 0; i < given->count; i++) {
        const char* t = (const char*)given->items[i];
        int j;
        if (t[0] != '$') { fcListAdd(g->c, out, (void*)t); continue; }
        j = atoi(t + 1);
        fcListAdd(g->c, out, (void*)(j < args->count ? (const char*)args->items[j] : ""));
    }
    AddClassTArgs(g, rc->base->name, fgJoin(g->c, out, "|"));
}
/* Collects the constant type arguments of the calls and `new`s of a chunk (and the base type arguments of the classes). */
static void CollectTArgTexts(FgGen* g, FgFunc* f) {
    FgCode code = f->decoded;
    int i;
    for (i = 0; i < code.n; i++) {
        const char* text;
        int n;
        FgInstr* next;
        if (code.p[i].op != OP_SetTypeArgs) continue;
        text = fgConstStr(f->chunk, code.p[i].a[0]);
        n = i + 1;
        if (n < code.n && code.p[n].op == OP_CopyArgs) n++;
        if (n >= code.n) continue;
        next = &code.p[n];
        if (code.p[i].a[1] == 0) {
            if (next->op == OP_NewObject || next->op == OP_NewObjectOwned) AddClassTArgs(g, fgConstStr(f->chunk, next->a[0]), text);
        }
        else if (next->op == OP_CallMethod) AddTArgText(g, g->callTArgTexts, fgNameArgcKey(g, fgConstStr(f->chunk, next->a[0]), next->a[1]), text);
        else if (next->op == OP_CallStaticMethod || next->op == OP_CallBaseMethod) AddTArgText(g, g->callTArgTexts, fgNameArgcKey(g, fgConstStr(f->chunk, next->a[1]), next->a[2]), text);
    }
    for (i = 0; i < g->classList->count; i++) {
        FgClassInfo* ci = (FgClassInfo*)g->classList->items[i];
        FcList* given = ci->rc->baseTypeArgs;
        int k;
        bool dollar = false;
        if (!given || !ci->rc->base) continue;
        for (k = 0; k < given->count; k++) if (((const char*)given->items[k])[0] == '$') dollar = true;
        if (!dollar) AddClassTArgs(g, ci->rc->base->name, fgJoin(g->c, given, "|"));
    }
}

/* The method name and number of parameters of a method of a class (false for anything else). */
static bool MethodKey(FgGen* g, const FcProto* proto, const char** name, int* argc) {
    FC_DICT_EACH(g->program->program->classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        FC_DICT_EACH(rc->methods, m) {
            FcList* l = (FcList*)m->value;
            int i;
            for (i = 0; i < l->count; i++) if (l->items[i] == proto) { *name = (const char*)m->key; *argc = proto->paramCount; return true; }
        }
    }
    return false;
}

/* The object whose type arguments are asked for: `obj` its C as an `Obj*` (NULL: none knows them - static code), `value` the C of the Value it is in (NULL: only the
 * object is known; the owner of a `class extends T[]` is an array and has no `Obj*`) */
typedef struct FgOwner { const char* obj; const char* value; } FgOwner;
static const FgOwner fgNoOwner = { NULL, NULL };
static FgOwner OwnerIn(FgGen* g, const char* value) { FgOwner o; o.obj = fcFmt(g->c, "objAt(%s)", value); o.value = value; return o; }
static FgOwner OwnerObj(const char* obj) { FgOwner o; o.obj = obj; o.value = NULL; return o; }
static FgOwner OwnerSelf(void) { FgOwner o; o.obj = "(self.kind == K_Class ? objAt(self) : NULL)"; o.value = "self"; return o; }
/* The C of a type argument (`const TArg*`); `c` NULL: `any`, or one that the code here does not know. In the output: TArgText */
typedef struct FgTArgC { const char* c; } FgTArgC;
static FgTArgC TArgC(const char* c) { FgTArgC t; t.c = c; return t; }
static const char* OrNull(const char* c) { return c ? c : "NULL"; }
static const char* TArgText(FgTArgC t) { return OrNull(t.c); }
/* Is the C of a slot the object of the running method (xSR gives `this` as `self`)? */
static bool IsThis(const char* slot) { return streq0(slot, "self"); }
static const char* TArgOfExpr(FgGen* g, const char* cls, int k, FgOwner owner);
static const char* StringConstant(FgGen* g, const char* text);
static const char* FieldArrayCheck(FgGen* g, const FcRtClass* rc, const char* name, const char* v, FgOwner obj, const char* list, bool* usesList);
static const char* FieldArrayCheckX(FgGen* g, const FcRtClass* rc, const char* name, FgOwner obj) { return FieldArrayCheck(g, rc, name, "x", obj, NULL, NULL); }
static const char* TArgRef(FgGen* g, const char* text);
static const char* SpecArgTest(FgGen* g, const FcProto* spec, int i, const char* v, int type, const char* recv);
static int KindOfDeclared(int declared);

static const char* ParamTests(FgGen* g, FcList* ps) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 0; i < ps->count; i++) { FgSpecParam* p = (FgSpecParam*)ps->items[i]; fcBufFmt(&b, " && %s", KindTest(g, fcFmt(g->c, "P%d", p->slot), p->kind, p->unit)); }
    return fcBufDone(g->c, &b);
}

/* (a specialization written by hand for `int` is the one of `defined int` too: compared without the `defined`; the C as it was for a program without one) */
static const char* PlainTArgC(FgGen* g, const char* expr) { return g->definedTArgs || Modular ? fcFmt(g->c, "targPlain(%s)", expr) : expr; }
/* Is the type argument `expr` the type `ref` a specialization was written for? In a program of one piece each type has one TArg; with modules the `int` of the
 * program is not the `int` of the library that has `List.SetIndex<int>` (targSame, fire_rt.h) */
static const char* SameTArgC(FgGen* g, const char* expr, const char* ref) { return fcFmt(g->c, Modular ? "targSame(%s, %s)" : "%s == %s", PlainTArgC(g, expr), ref); }
static const char* PlainTArgList(FgGen* g, const char* text) {
    FcList* parts;
    int i;
    if (!strchr(text, '!')) return text;
    parts = fgSplit(g->c, text, '|');
    for (i = 0; i < parts->count; i++) parts->items[i] = (void*)fcTArgBare(g->c, (const char*)parts->items[i]);
    return fgJoin(g->c, parts, "|");
}
static void NoteDefinedTArgs(FgGen* g) { if (!g->definedTArgs) { g->definedTArgs = true; g->version++; } }

/* The trampoline of a generic method: a call whose type arguments and arguments fit one of its copies goes there. */
static const char* Trampoline(FgGen* g, FgFunc* f) {
    FcBuf lines = {0};
    FcBuf ab = {0};
    FcProto* proto = f->proto;
    FcDict* handTexts;
    const char* args;
    const char* mname;
    int margc, i, k;
    if (f->specParams || !proto || !(f->kind == FK_Method || f->kind == FK_Static)) return "";
    fcBufStr(&ab, "");
    if (fgHasSelf(f)) fcBufStr(&ab, "self");
    for (i = 0; i < fgParamCount(f); i++) fcBufFmt(&ab, "%sP%d", ab.len ? ", " : "", i);
    args = fcBufDone(g->c, &ab);
    fcBufStr(&lines, "");
    /* the typed specializations written in the class (`Add<int>(int item)` beside `Add(T item)`, SPEC 5.8.1): first, by the type arguments of the object */
    handTexts = fcDictNew(g->c, FC_KEY_STR);
    if (fgHasSelf(f) && proto->specializations)
        for (i = 0; i < proto->specializations->count; i++) {
            FcProto* specProto = (FcProto*)proto->specializations->items[i];
            FgFunc* target;
            FcBuf tests = {0};
            FcBuf fits = {0};   /* (the kinds of the arguments first: they are cheaper to ask than the type arguments) */
            if (!specProto->specOwner || !specProto->specArgs) continue;
            fcSetAdd(handTexts, fcFmt(g->c, "%s:%s", specProto->specOwner, fgJoin(g->c, specProto->specArgs, "|")));   /* (for `defined int` too: PlainTArgList) */
            target = GetFunc(g, specProto, FK_Method, 0);
            fcBufStr(&tests, ""); fcBufStr(&fits, "");
            for (k = 0; k < specProto->specArgs->count; k++) {
                const char* t = (const char*)specProto->specArgs->items[k];
                if (!streq0(t, "any")) fcBufFmt(&tests, " && %s", SameTArgC(g, TArgOfExpr(g, specProto->specOwner, k, OwnerIn(g, "self")), TArgRef(g, t)));
            }
            for (k = 0; k < fgParamCount(f); k++) fcBufStr(&fits, SpecArgTest(g, specProto, k, fcFmt(g->c, "P%d", k), TypeUnknown, "self"));
            fcBufFmt(&lines, "    if (self.kind == K_Class%s%s) return %s%s(%s);\n", fcBufDone(g->c, &fits), fcBufDone(g->c, &tests), target->name, Wrapped ? "_b" : "", args);
        }
    /* the type arguments of the call of a generic method */
    if (f->hasCallTArgs && MethodKey(g, proto, &mname, &margc)) {
        FcDict* texts = (FcDict*)fcDictGet(g->callTArgTexts, fgNameArgcKey(g, mname, margc));
        if (texts) {
            FcList* sorted = fgSortedKeys(g->c, texts, true);
            for (i = 0; i < sorted->count; i++) {
                const char* text = (const char*)sorted->items[i];
                FcList* parts = fgSplit(g->c, text, '|');
                FcList* ps = SpecParamsFor(g, proto, "", parts);
                FgFunc* spec;
                FcBuf targs = {0};
                if (!ps) continue;
                spec = SpecFunc(g, f, fcFmt(g->c, "m:%s", text), text, ps);
                fcBufStr(&targs, "");
                for (k = 0; k < parts->count || k < proto->typeParamCount; k++) {
                    const char* t = k < parts->count ? (const char*)parts->items[k] : "";
                    /* (one the text does not name - `f.Two<int>(1, "b")` through `any` - is not known in that copy: only for a call that does not know it) */
                    fcBufFmt(&targs, " && ((TArgs)g_callTArgs)[%d] == %s", k, *t ? TArgRef(g, t) : "NULL");
                }
                fcBufFmt(&lines, "    if (g_callTArgs%s%s) return %s%s(%s);\n", fcBufDone(g->c, &targs), ParamTests(g, ps), spec->name, Wrapped ? "_b" : "", args);
            }
        }
    }
    /* the type arguments of the object (a method of a generic class, or of a class derived from one) */
    if (fgHasSelf(f)) {
        FgCode code = fgDecodedOf(g, proto->chunk);
        FcList* owners = fcListNew(g->c);
        for (i = 0; i < code.n; i++) {
            const char* o;
            if (code.p[i].op != OP_GuardLocalType) continue;
            o = FG_SPEC(fgConstStr(proto->chunk, code.p[i].a[1]))->typeParamClass;
            if (o && *o && !fcListHasStr(owners, o)) fcListAdd(g->c, owners, (void*)o);
        }
        for (i = 0; i < owners->count; i++) {
            const char* owner = (const char*)owners->items[i];
            FcDict* classTexts = (FcDict*)fcDictGet(g->classTArgTexts, owner);
            FcList* sorted;
            int t;
            if (!classTexts) continue;
            sorted = fgSortedKeys(g->c, classTexts, true);
            for (t = 0; t < sorted->count; t++) {
                const char* text = (const char*)sorted->items[t];
                FcList* parts;
                FcList* ps;
                FgFunc* spec;
                FcBuf targs = {0};
                if (fcDictHas(handTexts, fcFmt(g->c, "%s:%s", owner, PlainTArgList(g, text)))) continue;   /* (written by hand) */
                parts = fgSplit(g->c, text, '|');
                if (!(ps = SpecParamsFor(g, proto, owner, parts))) continue;
                spec = SpecFunc(g, f, fcFmt(g->c, "c:%s:%s", owner, text), NULL, ps);
                fcBufStr(&targs, "");
                for (k = 0; k < parts->count; k++) {
                    int kind, unit;
                    if (SpecKind(g, (const char*)parts->items[k], &kind, &unit)) fcBufFmt(&targs, " && %s == %s", TArgOfExpr(g, owner, k, OwnerIn(g, "self")), TArgRef(g, (const char*)parts->items[k]));
                }
                if (!spec->specClassArgs) {   /* (the same for the same key: kept from the first time, in the context's arena) */
                    int a;
                    fgPermIn(g);
                    spec->specClassOwner = fcStr(g->c, owner);
                    spec->specClassArgs = fcListNew(g->c);
                    for (a = 0; a < parts->count; a++) fcListAdd(g->c, spec->specClassArgs, (void*)fcStr(g->c, (const char*)parts->items[a]));
                    fgPermOut(g);
                }
                fcBufFmt(&lines, "    if (self.kind == K_Class%s%s) return %s%s(%s);\n", ParamTests(g, ps), fcBufDone(g->c, &targs), spec->name, Wrapped ? "_b" : "", args);
            }
        }
    }
    return fcBufDone(g->c, &lines);
}

/* SpecArgTest: the test that argument `i` (`v`, of static type `type`) fits parameter i of a specialization as it is */
static const char* SpecArgKindTest(FgGen* g, const FcProto* spec, int i, const char* v, int type);
static const char* SpecArgTest(FgGen* g, const FcProto* spec, int i, const char* v, int type, const char* recv) {
    const char* test = SpecArgKindTest(g, spec, i, v, type);
    FcBuf defined = {0};
    int k;
    /* (a `defined int` where the specialization is one for `int`: undefined is refused by the general method, whose parameter is the `T` - vmSpecializationFor) */
    if (!(g->definedTArgs || Modular) || !spec->specOwner || !spec->specArgs || ((type & TypeNone) == 0 && type != TypeUnknown && !IsNullable(type))) return test;
    for (k = 0; k < spec->specArgs->count; k++)
        if (!streq0((const char*)spec->specArgs->items[k], "any")) {   /* (asked before the type arguments, see SpecTest: an object without any has NULL here) */
            const char* targ = TArgOfExpr(g, spec->specOwner, k, OwnerIn(g, recv));
            fcBufFmt(&defined, "%s(%s && %s->plain)", defined.len ? " || " : "", targ, targ);
        }
    return defined.len ? fcFmt(g->c, " && (%s.kind != K_Undefined || !(%s))%s", v, fcBufDone(g->c, &defined), test) : test;
}
static const char* SpecArgKindTest(FgGen* g, const FcProto* spec, int i, const char* v, int type) {
    int declared = spec->specParamKinds && spec->specParamKindCount >= 0 && i < spec->specParamKindCount ? spec->specParamKinds[i] : 0;
    int kind;
    bool nonNull, unitless;
    const char* kc;
    const char* fits;
    if (declared == 0) return "";
    kind = KindOfDeclared(declared);
    nonNull = fgDkIsNonNull(declared); unitless = fgDkIsUnitless(declared);
    if ((type & TypeNone) == 0 && type != TypeUnknown && BaseKindOfType(type) == kind && (!unitless || kind == KindBool || kind == KindWord || UnitOfType(type) == 0)
        && (!nonNull || !IsNullable(type)) && (kind != KindInt || (type & NarrowBit) != 0)) return "";
    kc = kind == KindInt ? "K_Int" : kind == KindFloat ? "K_Float" : kind == KindBool ? "K_Bool" : kind == KindWord ? "K_Word" : "K_Char";
    fits = fcFmt(g->c, "%s.kind == %s%s%s", v, kc, unitless && (kind == KindInt || kind == KindFloat) ? fcFmt(g->c, " && %s.unit == 0", v) : "",
        kind == KindInt ? fcFmt(g->c, " && %s.wide == 0 && %s.reserved == 0", v, v) : "");
    return nonNull ? fcFmt(g->c, " && (%s)", fits) : fcFmt(g->c, " && (%s.kind == K_Undefined || (%s))", v, fits);
}

typedef struct FgHandSpec { const char* condition; FgFunc* callee; FcProto* spec; } FgHandSpec;
static FcList* HandSpecCalls(FgGen* g, FcList* specs, const char* recv) {
    FcList* calls = fcListNew(g->c);
    int i, k;
    for (i = 0; i < specs->count; i++) {
        FcProto* spec = (FcProto*)specs->items[i];
        FcList* conds;
        FgHandSpec* h;
        if (!spec->specOwner || !spec->specArgs) continue;
        conds = fcListNew(g->c);
        for (k = 0; k < spec->specArgs->count; k++) {
            const char* t = (const char*)spec->specArgs->items[k];
            if (!streq0(t, "any")) fcListAdd(g->c, conds, (void*)SameTArgC(g, TArgOfExpr(g, spec->specOwner, k, OwnerIn(g, recv)), TArgRef(g, t)));
        }
        h = (FgHandSpec*)fcAlloc(g->c, sizeof *h);
        h->condition = fgJoin(g->c, conds, " && ");
        h->callee = GetFunc(g, spec, FK_Method, 0);
        h->spec = spec;
        fcListAdd(g->c, calls, h);
    }
    return calls;
}

/* A call of a specialization: do the arguments fit (`fits`: " && ..." of SpecArgTest) and are the type arguments its own - the arguments first, their kinds are cheaper to ask */
static const char* SpecTest(FgGen* g, const FgHandSpec* h, const char* fits) { return !*fits ? h->condition : !*h->condition ? fits + 4 : fcFmt(g->c, "%s && %s", fits + 4, h->condition); }

/* The type arguments of `this` as the class `owner` sees them, when the running code is a specialization or a copy for known type arguments; NULL otherwise. */
static FcList* KnownSelfTypeArgs(FgGen* g, FgFunc* f, const char* owner) {
    FcList* args = f->proto && f->proto->specArgs ? f->proto->specArgs : f->specClassArgs;
    FcRtClass* rc = f->chunk->ownerClass;
    const char* specOwner = f->proto && f->proto->specOwner ? f->proto->specOwner : f->specClassOwner;
    if (!args || !rc || !streq0(specOwner, rc->name)) return NULL;
    while (rc && !streq0(rc->name, owner)) {
        FcList* given = rc->baseTypeArgs ? rc->baseTypeArgs : fcListNew(g->c);
        FcList* outer = args;
        int i;
        args = fcListNew(g->c);
        for (i = 0; i < given->count; i++) {
            const char* t = (const char*)given->items[i];
            if (t[0] != '$') { fcListAdd(g->c, args, (void*)t); continue; }
            {
                char* end;
                long j = strtol(t + 1, &end, 10);
                fcListAdd(g->c, args, (void*)(end != t + 1 && !*end && j < outer->count ? (const char*)outer->items[j] : "any"));
            }
        }
        rc = rc->base;
    }
    return rc ? args : NULL;
}

/* Is the specialization certainly the one for `self`? */
static bool SpecKnownForSelf(FgGen* g, FgFunc* f, const FcProto* spec) {
    FcList* known;
    int k;
    if (!spec->specOwner || !spec->specArgs || !(known = KnownSelfTypeArgs(g, f, spec->specOwner)) || known->count != spec->specArgs->count) return false;
    for (k = 0; k < spec->specArgs->count; k++) {
        const char* t = (const char*)spec->specArgs->items[k];
        const char* kn = fcTArgBare(g->c, (const char*)known->items[k]);
        if (!(streq0(t, "any") || (streq0(t, kn) && !streq0(kn, "any")))) return false;
    }
    return true;
}
/* Do the type arguments of a specialization take those the type checker knows of a receiver ("int|string")? */
static bool SpecArgsFit(FgGen* g, FcList* specArgs, const char* known) {
    FcList* parts = fgSplit(g->c, known, '|');
    int k;
    if (parts->count != specArgs->count) return false;
    for (k = 0; k < specArgs->count; k++) if (!(streq0((const char*)specArgs->items[k], "any") || streq0((const char*)specArgs->items[k], fcTArgBare(g->c, (const char*)parts->items[k])))) return false;
    return true;
}

/* The declaration of what a method returns when it is a number or a bool: the DeclaredKind its return is checked against; -1 otherwise. */
static int DeclaredReturn(FgGen* g, const FcProto* proto) {
    FgCode code = fgDecodedOf(g, proto->chunk);
    int declared = -1, i;
    for (i = 1; i < code.n; i++) {
        int d, before;
        if (code.p[i].op != OP_Return) continue;
        if (code.p[i - 1].op == OP_LoadConst && fgConst(proto->chunk, code.p[i - 1].a[0])->kind == CK_Undefined) continue;
        if (code.p[i - 1].op != OP_GuardTop) return -1;
        d = (code.p[i - 1].a[0] + 1) & 0xFF;
        before = i - 2;
        while (before >= 0 && code.p[before].op == OP_GuardTop) before--;
        if (before >= 0 && code.p[before].op == OP_LoadConst && fgConst(proto->chunk, code.p[before].a[0])->kind == CK_Undefined) continue;
        if (before >= 0 && code.p[before].op == OP_CheckUnit && streq0(fgTrimStart(fgConstStr(proto->chunk, code.p[before].a[0]), '#'), "unitless")) d |= DK_UnitlessBit;
        if (declared >= 0 && declared != d) return -1;
        declared = d;
    }
    return declared;
}

/* The static type of a value checked against a declared number kind without a unit, or bool (GuardTop): TypeUnknown for anything else. */
static int DeclaredResultType(int declared) {
    int kind = KindOfDeclared(declared);
    bool nonNull = fgDkIsNonNull(declared);
    if (kind == KindBool) return TypeOf(KindBool, 0) | (nonNull ? 0 : NullableBit);
    if (!(kind == KindInt || kind == KindFloat) || !fgDkIsUnitless(declared)) return TypeUnknown;
    if (kind == KindFloat) return TypeOf(KindFloat, 0) | (nonNull ? 0 : NullableBit);
    return TypeOf(KindInt, 0) | (nonNull ? (fgDkKeepsWidth(declared) ? 0 : NarrowBit) : NullableBit | CutBit);
}

/* What a method certainly gives, by its bytecode alone: TypeUndefined where every `return` is one without a value, the number or bool it is declared to give
 * (DeclaredReturn); TypeUnknown otherwise. For a method of another module, whose C is not looked at: it is a part of the hash of its interface (fgAbiProto). */
static int CodeReturnTypeOf(FgGen* g, const FcProto* proto) {
    FgCode code;
    int i, k, declared;
    bool nothing = true;
    if (!proto->chunk) return TypeUnknown;
    code = fgDecodedOf(g, proto->chunk);
    for (i = 0; i < code.n && nothing; i++) {
        if (code.p[i].op != OP_Return) continue;
        if (i == 0 || code.p[i - 1].op != OP_LoadConst || fgConst(proto->chunk, code.p[i - 1].a[0])->kind != CK_Undefined) nothing = false;
        for (k = 0; k < code.n && nothing; k++) {   /* (a jump to the `return` itself brings another value: any operand that could be its address) */
            int o;
            for (o = 0; o < code.p[k].n; o++) if (code.p[k].a[o] == code.p[i].addr) nothing = false;
        }
    }
    if (nothing) return TypeUndefined;
    return (declared = DeclaredReturn(g, proto)) != -1 ? DeclaredResultType(declared) : TypeUnknown;
}
static int CodeReturnType(FgGen* g, const FcProto* proto) {   /* (once per method and generation) */
    void* known;
    int type;
    if (!g->codeReturns) g->codeReturns = FG_PERM(FcDict*, fcDictNew(g->c, FC_KEY_PTR));
    if (fcDictTry(g->codeReturns, proto, &known)) return FC_VALI(known);
    type = CodeReturnTypeOf(g, proto);
    FG_PERM_DO(fcDictPut(g->codeReturns, proto, FC_IVAL(type)));
    return type;
}

static FgFunc* GetFunc(FgGen* g, FcProto* proto, FgFuncKind kind, int captureCount) {
    FgFunc* existing;
    FgFunc* func;
    FgModuleSpec* module;
    const char* key;
    static const char* const kindNames[] = { "Main", "Static", "Method", "Ctor", "Init", "Dtor", "Lambda", "FireBody" };
    if (g->demandOwner && !g->keeping) NoteMadeBy(g, DemandOwnerOf(proto->chunk));   /* (a library: the class whose code this calls is reached with the caller's) */
    existing = (FgFunc*)fcDictGet(g->funcByProto, proto);
    if (existing) {
        if (existing->kind != kind) FG_NOTSUP("a function is used both as %s and as %s: %s", kindNames[existing->kind], kindNames[kind], Describe(g, proto));
        if (existing->captureCount != captureCount) FG_NOTSUP("a lambda is created with different numbers of captures");
        return existing;
    }
    fgNewEntry(g, FGT_Functions, Describe(g, proto));
    fgPermIn(g);
    func = fgFuncNew(g, proto, proto->chunk, kind, g->funcs->count);
    func->captureCount = captureCount;
    if (Modular && ProtoKey(g, proto, &module, &key) && module) {
        /* a member of a class of a library module: called by its exported name - generated by its module, declared everywhere else */
        func->exportName = ExportName(g, module, key);
        func->external = module != g->self;
        if (kind != FK_Main) func->name = func->exportName;
    }
    fcListAdd(g->c, g->funcs, func);
    fcDictPut(g->funcByProto, proto, func);
    g->version++;
    fgPermOut(g);
    return func;
}

/* The value of a `readonly` static field whose initializer is a constant: only its initializer sets it, so every read is that constant. NULL for any other field. */
static const FcConst* ConstantStatic(FgGen* g, const char* className, const char* field) {
    FcRtClass* rc = fgClassOf(g, className);
    const FcRtClass* owner;
    FcProto* init = NULL;
    FgCode code;
    const FcConst* c;
    int i;
    if (!rc || !(owner = fgFindStaticFieldOwner(rc, field)) || !owner->readonlyStatics || !fcDictHas(owner->readonlyStatics, field)) return NULL;
    for (i = 0; i < owner->staticFieldNames->count; i++) if (streq0((const char*)owner->staticFieldNames->items[i], field)) { init = (FcProto*)owner->staticFieldInits->items[i]; break; }
    if (!init) return NULL;
    code = fgDecodedOf(g, init->chunk);
    if (code.n < 2 || code.p[0].op != OP_LoadConst || code.p[1].op != OP_Return) return NULL;
    c = fgConst(init->chunk, code.p[0].a[0]);
    return c->kind == CK_Int || c->kind == CK_Float || c->kind == CK_Bool || c->kind == CK_Char || c->kind == CK_Word || c->kind == CK_String ? c : NULL;
}

static FgClassInfo* RegisterClass(FgGen* g, const char* name) {
    FgClassInfo* info;
    FgClassInfo* foreign;
    FcRtClass* rc;
    void* fixedId;
    int id;
    if (LibraryRole && !g->keeping && g->self && g->classList->count >= g->self->classes->count) { fcSetAdd(g->demandedClasses, name); NoteMadeBy(g, name); }
    info = (FgClassInfo*)fcDictGet(g->classes, name);
    if (info) return info;
    rc = FindClass(g, name);
    if ((foreign = FG_PERM(FgClassInfo*, ForeignClass(g, name, rc))) != NULL) return foreign;
    fgNewEntry(g, FGT_Classes, name);
    fgPermIn(g);   /* (a class lives for the whole generation) */
    id = !g->fixedIds ? g->classList->count : fcDictTry(g->fixedIds, name, &fixedId) ? FC_VALI(fixedId) - 1 : g->nextClassId++;
    info = (FgClassInfo*)fcAlloc(g->c, sizeof *info);
    info->rc = rc;
    info->id = id;
    info->idText = LibraryRole ? fcFmt(g->c, "(%s + %du)", ModuleBase(g, g->self), id) : NULL;
    fcDictPut(g->classes, rc->name, info);
    fcListAdd(g->c, g->classList, info);
    g->version++;
    fgPermOut(g);
    return info;
}

static int StaticFieldIndex(FgGen* g, const char* className, const char* field) {
    const FcRtClass* owner = fgFindStaticFieldOwner(FindClass(g, className), field);
    const char* key;
    void* v;
    int index;
    if (!owner) FG_NOTSUP("static field '%s.%s' not found", className, field);
    key = fcFmt(g->c, "%s\x01%s", owner->name, field);
    if (fcDictTry(g->staticFields, key, &v)) return FC_VALI(v) - 1;
    fgNewEntry(g, FGT_StaticFields, fcFmt(g->c, "%s.%s", owner->name, field));
    index = fcDictCount(g->staticFields);
    fcDictPut(g->staticFields, key, FC_IVAL(index + 1));
    g->version++;
    return index;
}
/* The C variable of a static field: `SF{n}`, or with modules (ROADMAP 9) a name every module knows - defined by the module of the class, declared by the
 * others; it can hold anything (other modules write it). */
static const char* StaticFieldVar(FgGen* g, const char* className, const char* field) {
    int index = StaticFieldIndex(g, className, field);
    const FcRtClass* owner;
    FgModuleSpec* m;
    const char* name;
    if (!Modular) return fcFmt(g->c, "SF%d", index);
    owner = fgFindStaticFieldOwner(FindClass(g, className), field);
    m = ModuleOf(g, owner);
    name = fcFmt(g->c, "SFx_%s_%s_%s", m ? m->id : "prog", Mangle(g, owner->name), Mangle(g, field));
    if (!VarRef(g, name)) { MarkVarRef(g, name); JoinVarType(g, name, TypeUnknown); }
    return name;
}

/* ---- fields ---- */
static bool RestrictedField(FgGen* g, const char* name);
static bool RestrictedMethodName(FgGen* g, const char* name);
static bool AccessAllowed(const FcRtClass* caller, const FcRtClass* declaring, int access);

static int NarrowKind(FgGen* g, const char* name);
static void FieldPlace(FgGen* g, const FcRtClass* rc, int index, int* slot, int* half);
enum { NARROW_ALL = 1, NARROW_NONE = 2, NARROW_SOME = 3 };
/* The index of field `name` in every object an `rc` can be; -1 when an access check needs the field helpers, or the index differs. (A field has its place from the
 * class that declares it, also in a class of another module that is derived from it. A property of the same name in another class does not matter: every object
 * here has the field, which goes before a property. The threads: FIRE_DOM_TAKE of a read, DirectSetField.) */
static int DirectFieldIndex(FgGen* g, const FcRtClass* rc, const char* name, FgFunc* from) {
    bool restricted;
    int index = -1, rawOff = INT32_MIN, place = -1, i;
    FcList* inst;
    restricted = RestrictedField(g, name);
    if (restricted && !from) return -1;
    inst = InstancesOf(g, rc);
    for (i = 0; i < inst->count; i++) {
        FgClassInfo* c = (FgClassInfo*)inst->items[i];
        int k = fgFieldIndexOf(g, c->rc, name), access, off;
        const FcRtClass* declaring;
        if (k < 0 || (index >= 0 && index != k)) return -1;
        if (restricted && (declaring = fgFieldAccess(c->rc, name, &access)) != NULL && !AccessAllowed(from->chunk->ownerClass, declaring, access)) return -1;
        off = RawLayoutOf(g, c->rc)->off[k];
        if (rawOff != INT32_MIN && rawOff != off) return -1;
        rawOff = off;
        index = k;
        if (NarrowKind(g, name) == NARROW_SOME) {   /* (one place in every class it can be) */
            int slotAt, halfAt;
            FieldPlace(g, c->rc, k, &slotAt, &halfAt);
            if (place != -1 && place != slotAt * 4 + halfAt + 1) return -1;
            place = slotAt * 4 + halfAt + 1;
        }
    }
    return index;
}

/* Is the field `name` narrow? NARROW_ALL: in every class that has a field of this name; NARROW_SOME: in every class but those that declare it wider than the program's
 * int (`int[64] index`: the enumerator of the prelude does, a class of the program with an `int index` stays small); NARROW_NONE: in no class. */
static int NarrowKind(FgGen* g, const char* name) {
    void* known;
    bool ok = true, wide = false;
    int tag = -100, answer;
    if (!NarrowFieldsOn || fgFieldAddressTaken(g, name)) return NARROW_NONE;
    if (fcDictTry(g->narrowEligible, name, &known)) return FC_VALI(known);
    FC_DICT_EACH(g->program->program->classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        FcFieldInfo* info = NULL;
        const FcRtClass* c;
        int kind, t;
        bool eligible;
        if (!fgHasField(g, rc, name)) continue;
        for (c = rc; c && !info; c = c->base) info = fgOwnField(c, name);
        kind = info && !info->isStatic ? info->requiredKind : 0;
        t = kind == 0 ? -1 : fgDkTagOf(kind);
        if (t == TAG_Int && fgDkKeepsWidth(kind) && g->program->intWidth <= 32) { wide = true; continue; }
        eligible = t == TAG_Int ? g->program->intWidth <= 32 && !fgDkKeepsWidth(kind) : t == TAG_Float ? g->program->floatWidth == 32 : t == TAG_Bool;
        if (!eligible || (tag != -100 && tag != t)) { ok = false; break; }
        tag = t;
    }
    answer = !ok || (wide && tag != TAG_Int) ? NARROW_NONE : wide ? NARROW_SOME : NARROW_ALL;
    fcDictPut(g->narrowEligible, fcStr(g->c, name), FC_IVAL(answer));
    return answer;
}
static bool NarrowName(FgGen* g, const char* name) { return NarrowKind(g, name) == NARROW_ALL; }
/* ... and is it in the class `rc`? */
static bool NarrowIn(FgGen* g, const FcRtClass* rc, const char* name) {
    int narrow = NarrowKind(g, name);
    const FcFieldInfo* info = NULL;
    const FcRtClass* c;
    if (narrow != NARROW_SOME) return narrow == NARROW_ALL;
    for (c = rc; c && !info; c = c->base) info = fgOwnField(c, name);
    return info != NULL && !fgDkKeepsWidth(info->requiredKind);
}

typedef struct FgLayout { int* slot; int* half; int count; int stampAddr; bool stampThreads; int names; } FgLayout;
static FgLayout* LayoutOfCore(FgGen* g, const FcRtClass* rc) {
    FcList* names = FG_NAMES(rc);
    FgLayout* l = (FgLayout*)fcAlloc(g->c, sizeof *l);
    int next = 0, open = -1, i;
    l->slot = (int*)fcAlloc(g->c, sizeof(int) * (size_t)(names->count + 1));
    l->half = (int*)fcAlloc(g->c, sizeof(int) * (size_t)(names->count + 1));
    for (i = 0; i < names->count; i++) {
        if (RawTypeAt(g, rc, i) != 0) { l->slot[i] = -1; l->half[i] = -1; continue; }
        if (NarrowIn(g, rc, (const char*)names->items[i])) {
            if (open >= 0) { l->slot[i] = open; l->half[i] = 1; open = -1; }
            else { l->slot[i] = next; l->half[i] = 0; open = next++; }
        }
        else { l->slot[i] = next++; l->half[i] = -1; }
    }
    l->count = next;
    return l;
}
static FgLayout* LayoutOf(FgGen* g, const FcRtClass* rc) {
    FgLayout* cached = (FgLayout*)fcDictGet(g->layouts, rc);
    FgLayout* layout;
    int names = FG_NAMES(rc)->count;
    if (cached && cached->stampAddr == fcDictCount(g->fieldAddressTaken) && cached->stampThreads == g->usesThreads && cached->names == names) return cached;
    layout = FG_PERM(FgLayout*, LayoutOfCore(g, rc));   /* (a cache of the whole generation) */
    layout->stampAddr = fcDictCount(g->fieldAddressTaken);
    layout->stampThreads = g->usesThreads;
    layout->names = names;
    fcDictPut(g->layouts, rc, layout);
    return layout;
}
static int SlotCount(FgGen* g, const FgClassInfo* cls) { return LayoutOf(g, cls->rc)->count; }
/* A class whose layout has the field `index`: `rc` itself, or one of the classes an object of it can be. */
static const FcRtClass* LayoutClass(FgGen* g, const FcRtClass* rc, int index) {
    FcList* inst;
    int i;
    if (index < FG_NAMES(rc)->count) return rc;
    inst = InstancesOf(g, rc);
    for (i = 0; i < inst->count; i++) { FcRtClass* c = ((FgClassInfo*)inst->items[i])->rc; if (index < FG_NAMES(c)->count) return c; }
    return rc;
}
/* The field with the index `index` of an object of `rc` (`obj`: an Obj*) as a Value. */
static const char* FieldRead(FgGen* g, const FcRtClass* rc, int index, const char* obj) {
    const char* rawRef = RawRef(g, rc, index, obj);
    FgLayout* layout;
    if (rawRef) {
        int rawType = RawTypeAt(g, LayoutClass(g, rc, index), index);
        return ScalarValueOf(g, KindOfType(rawType), UnitOfType(rawType), rawRef);
    }
    layout = LayoutOf(g, LayoutClass(g, rc, index));
    return layout->half[index] < 0 ? fcFmt(g->c, "objFields(%s)[%d]", obj, layout->slot[index]) : fcFmt(g->c, "nvGet(&objFields(%s)[%d], %d)", obj, layout->slot[index], layout->half[index]);
}
static void FieldPlace(FgGen* g, const FcRtClass* rc, int index, int* slot, int* half) {
    FgLayout* layout = LayoutOf(g, LayoutClass(g, rc, index));
    *slot = layout->slot[index];
    *half = layout->half[index];
}

static bool MayBeProbed(FgGen* g, const FcRtClass* rc, const char* name);
static const char* FieldTail(FgGen* g, const char* name, FgFunc* f, const char* list);
static bool FitsClassType(FgGen* g, int type, const char* spec);
static bool FitsTextType(FgGen* g, int type, const char* spec);
/* The place a check speaks of in its message: the C of the text, and whether it holds what a container keeps - a field, a return value (ClassGuard) */
typedef struct FgWhat { const char* c; bool keeps; } FgWhat;
static FgWhat FieldWhat(FgGen* g, const char* name) { FgWhat w; w.c = CString(g, fcFmt(g->c, "Field '%s'", name)); w.keeps = true; return w; }
static FgWhat WhatText(FgGen* g, const char* text) { FgWhat w; w.c = CString(g, text); w.keeps = fcStartsWith(text, "Field ") || fcStartsWith(text, "Return value"); return w; }
static const char* ClassGuard(FgGen* g, const char* value, const char* spec, FgWhat what, FgOwner owner, const char* callTArgs, const char* afterText);

/* the type of a declaration is a lambda type */
static bool fgIsLambdaSpec(FgGen* g, const char* spec) {
    const FgSpec* s = FG_SPEC(spec);
    return s->altCount == 1 && s->alts[0].count == 1 && !s->alts[0].conds[0]->isUnit && fgLambdaParamsOf(s->alts[0].conds[0]->name) >= 0;
}
/* Is a value of this static type certainly a number (or a bool) of the declared kind and unit - what the check of the declaration leaves as it is? */
static bool NumberFits(FgGen* g, const char* unit, int kind, int valueType) {
    int demanded;
    if (kind == 0 || IsNullable(valueType) || KindOfType(valueType) != KindOfDeclared(kind) || valueType == TypeNone
        || (KindOfDeclared(kind) == KindInt && (valueType & (NarrowBit | CutBit)) == 0)) return false;
    demanded = unit ? DemandedUnitId(g, unit) : fgDkIsUnitless(kind) ? 0 : -1;
    return KindOfDeclared(kind) == KindBool || (demanded >= 0 && UnitOfType(valueType) == demanded);
}
/* `obj.name = value` on an object of a known class: the checks of the field's declaration and the store by index, like sf_; NULL when the field helpers are needed.
 * width: the code for storeWidth where the code before the store has not seen to the width of the field (OpenWidth), 0: it has, or there is none. */
static const char* DirectSetField(FgGen* g, const FcRtClass* rc, const char* name, const char* obj, const char* value, int valueType, int width, FgFunc* from, bool nullable, bool objAlive) {
    FcList* inst = InstancesOf(g, rc);
    const char* unit;
    const char* requiredType;
    int index, kind, declaredKind, requiredArray, fieldSlot, fieldHalf, i, specArr;
    bool cutWide, arrayKnown, checksThrow, mayBeProbed;
    const char* checks;
    const char* put;
    const char* rawPut;
    const char* store;
    const char* tail;
    const char* probed;
    const char* notObject;
    const char* dead;
    const char* ofParamCheck;
    bool onlyAlive, ownFields;
    /* (a frozen object: its fields are written only while it is constructed - frzInit in the helper `sf_`. `this.f = x` in a constructor of its class is that:
     * a constructor runs only on the object a `new` is making, so the store needs no look at the chain of g_frzInit. A lambda of the constructor is a function
     * of its own, a method it calls too.) */
    if (!(from && from->kind == FK_Ctor && IsThis(obj) && fgHasSelf(from) && from->chunk->ownerClass && from->chunk->ownerClass->isFrozen))
        for (i = 0; i < inst->count; i++) if (((FgClassInfo*)inst->items[i])->rc->isFrozen) return NULL;
    if ((index = DirectFieldIndex(g, rc, name, from)) < 0) return NULL;
    unit = fgFieldRequiredUnit(rc, name);
    kind = fgFieldRequiredKind(rc, name);
    requiredType = fgFieldRequiredType(rc, name);
    if (requiredType && IsThis(obj) && fgIsLambdaSpec(g, requiredType)) requiredType = NULL;   /* (`this.f = x`: its type is known, the compiler has checked the value) */
    /* (the class is proven: what is left of the check is that the object is not destroyed - SPEC 2.5; its type does not say that) */
    onlyAlive = requiredType && FitsClassType(g, valueType, requiredType);
    if (onlyAlive || (requiredType && FitsTextType(g, valueType, requiredType))) requiredType = NULL;
    if (kind != 0 && fgDkIsString(kind) && BaseKindOfType(valueType) == KindStr && (valueType & TypeNone) == 0 && !(fgDkIsNonNull(kind) && IsNullable(valueType))) kind = 0;
    if (NumberFits(g, unit, kind, valueType)) { unit = NULL; kind = 0; }
    declaredKind = fgFieldRequiredKind(rc, name);
    cutWide = kind == 0 && declaredKind != 0 && fgDkTagOf(declaredKind) == TAG_Int && !fgDkKeepsWidth(declaredKind) && g->program->intWidth < 64;
    requiredArray = fgFieldRequiredArray(rc, name);
    arrayKnown = requiredArray != 0 && (requiredArray >> 8) == 1 && !fgFieldArrayHasUnit(rc, name) && BaseKindOfType(valueType) == KindArr
        && (valueType & TypeNone) == 0 && UnitOfType(valueType) == (requiredArray & 0xFF)
        /* (a plain field: the value known as a plain array may be a defined one that a site kept - the store makes the copy, typeArrayAt) */
        && (fgAeIsDefined(requiredArray & 0xFF) || fgAeTypeOf(requiredArray & 0xFF) == AE_U8 || fgAeTypeOf(requiredArray & 0xFF) == AE_Word);
    {
        /* (the order matters: each part may register strings, units and type arguments, and their numbers are in the C) */
        const char* c1 = unit ? fcFmt(g->c, "x = %s; ", AdaptUnitCall(g, "x", unit)) : "";
        const char* c2 = kind != 0 ? fcFmt(g->c, "%s ", FieldKindCheck(g, name, kind)) : cutWide ? "x = intProgram(x); " : "";
        const char* c2w = width ? fcFmt(g->c, "x = storeWidth(x, %d); ", width) : "";
        const char* c3 = requiredType ? fcFmt(g->c, "%s ", ClassGuard(g, "x", requiredType, FieldWhat(g, name), OwnerIn(g, obj), NULL, ""))
            : onlyAlive ? "if (x.kind == K_Class && FIRE_UNLIKELY(!leafAlive(x))) destroyedError(x); " : "";
        const char* c4 = requiredArray != 0 && !arrayKnown ? fcFmt(g->c, "%s ", FieldArrayCheckX(g, rc, name, OwnerIn(g, obj))) : "";
        ofParamCheck = "";
        if (requiredArray == 0 && !(IsThis(obj) && (specArr = SpecArrayOfParamType(g, from, rc, name)) >= 0 && (valueType & ~NullableBit) == (specArr & ~NullableBit))) {
            const char* chk = FieldArrayCheckX(g, rc, name, OwnerIn(g, obj));
            ofParamCheck = *chk ? fcFmt(g->c, "%s ", chk) : "";
        }
        checks = fcFmt(g->c, "%s%s%s%s%s%s", c1, c2, c2w, c3, c4, ofParamCheck);
    }
    FieldPlace(g, rc, index, &fieldSlot, &fieldHalf);
    rawPut = RawRef(g, rc, index, fcFmt(g->c, "objAt(%s)", obj));
    put = rawPut ? fcFmt(g->c, "%s = %s;", rawPut, RawFromValue(g, RawTypeAt(g, LayoutClass(g, rc, index), index), "x"))
        : fieldHalf >= 0 ? fcFmt(g->c, "nvSet(&objFields(objAt(%s))[%d], %d, x);", obj, fieldSlot, fieldHalf)
        : declaredKind != 0 && !fgDkIsString(declaredKind) ? fcFmt(g->c, "objFields(objAt(%s))[%d] = x;", obj, fieldSlot) : fcFmt(g->c, "setFieldAt(%s, %d, x);", obj, fieldSlot);
    checksThrow = onlyAlive || unit != NULL || kind != 0 || width != 0 || requiredType != NULL || (requiredArray != 0 && !arrayKnown);
    mayBeProbed = MayBeProbed(g, rc, name);
    /* (modules: the value fits and has its slot - one call that stores it (fieldPut), the helper only for a probe, a fire thread or a destroyed object) */
    if (Modular && !rawPut && fieldHalf < 0 && !g->setGives && !unit && kind == 0 && !cutWide && !width && !requiredType && (requiredArray == 0 || arrayKnown) && !*ofParamCheck) {
        g->lastSetMayThrow = true;
        return fcFmt(g->c, "if (FIRE_UNLIKELY(!%s(%s, %d, %s))) %s(%s, %s%s);", onlyAlive ? "fieldPutAlive" : "fieldPut", obj, fieldSlot, value, FieldFn(g, "sf", name), obj, value,
            FieldTail(g, name, from, "NULL"));
    }
    /* (threads, a library: the helper is called at the place as well, so the direct store is worth its code only where it is a plain number - ui: +2 % of code, +17 % of compile time otherwise -
     * and where an object gets its first values: `this.x = x` in a constructor) */
    ownFields = (from->kind == FK_Ctor || from->kind == FK_Init) && IsThis(obj) && !requiredType && (requiredArray == 0 || arrayKnown) && !*ofParamCheck;
    if ((g->usesThreads || LibraryRole) && (!rawPut || checksThrow || nullable) && !ownFields) return NULL;
    store = checksThrow && g->usesExceptions ? fcFmt(g->c, "if (FIRE_LIKELY(!g_unwind.active)) %s", put) : put;
    tail = FieldTail(g, name, from, "NULL");
    /* (a fire thread and an object of the globals: the store may need a section and may move the value to the main program - the helper does it) */
    probed = mayBeProbed || g->usesThreads ? fcFmt(g->c, "if (FIRE_UNLIKELY(%s%s%s)) %s(%s, x%s); else ", g->usesThreads ? fcFmt(g->c, "foreignObj(%s)", obj) : "", mayBeProbed && g->usesThreads ? " || " : "",
        mayBeProbed ? fcFmt(g->c, "(objAt(%s)->h.flags & 2)", obj) : "", FieldFn(g, "sf", name), obj, tail) : "";
    notObject = nullable ? fcFmt(g->c, "if (FIRE_UNLIKELY(%s.kind != K_Class)) %s(%s, x%s); else ", obj, FieldFn(g, "sf", name), obj, tail) : "";
    dead = objAlive && !nullable ? "" : fcFmt(g->c, "if (FIRE_UNLIKELY(!leafAlive(%s))) %s; else ", obj, DeadHolder(g, obj));
    g->lastSetMayThrow = checksThrow || nullable || *dead || mayBeProbed || g->usesThreads;
    return fcFmt(g->c, "{ Value x = %s; %s%s%s{ %s%s%s } }", value, notObject, dead, probed, checks, g->setGives && *checks ? fcFmt(g->c, "%s = x; ", value) : "", store);
}

static int OwnMethodIdKind(const char* name, int argc);
/* The one method `name(argc)` every object an `rc` can be runs; NULL when there is none, several, an access check, an ownership method or an actor needs the
 * dispatcher. With threads the call needs a way around it (cppgenerator7.c xAwayTest): a thread that calls a method of an object of the globals takes the dispatcher. */
static FcProto* DirectMethod(FgGen* g, const FcRtClass* rc, const char* name, int argc, FgFunc* from) {
    bool restricted;
    FcProto* proto = NULL;
    FcList* inst;
    int i;
    if (LibraryRole || g->openWorld || OwnMethodIdKind(name, argc) != 0) return NULL;
    restricted = RestrictedMethodName(g, name);
    inst = InstancesOf(g, rc);
    for (i = 0; i < inst->count; i++) {
        FgClassInfo* c = (FgClassInfo*)inst->items[i];
        FgFound found;
        if (c->rc->isActor || FG_OVERLOADED(c->rc, name, argc)) return NULL;
        found = FG_FIND(c->rc, name, argc);
        if (!found.proto || found.proto->isStatic || (proto && proto != found.proto)) return NULL;
        if (restricted && !AccessAllowed(from->chunk->ownerClass, found.grants, found.access)) return NULL;
        proto = found.proto;
    }
    return proto;
}

/* A program that others extend (linkage shared, a plugin): a value of the static type `rc` can be of a class nobody knows here, but an object of just this class
 * runs the method known here. The method, with the test of the receiver `recv` in `guard` ("... && "); NULL as in DirectMethod (threads: the test sees to them -
 * a thread takes the dispatcher, which looks after the objects of the main program). */
static FcProto* GuardedMethod(FgGen* g, const FcRtClass* rc, const char* name, int argc, FgFunc* from, const char* recv, const char** guard) {
    FgFound found;
    FgClassInfo* cls = (FgClassInfo*)fcDictGet(g->classes, rc->name);
    if (LibraryRole || !g->openWorld || !cls || rc->isActor || OwnMethodIdKind(name, argc) != 0 || FG_OVERLOADED(rc, name, argc)) return NULL;
    found = FG_FIND(rc, name, argc);
    if (!found.proto || found.proto->isStatic || (RestrictedMethodName(g, name) && !AccessAllowed(from->chunk->ownerClass, found.grants, found.access))) return NULL;
    *guard = fcFmt(g->c, "%sleafAlive(%s) && objAt(%s)->cls == %s && ", g->usesThreads ? "!g_isThread && " : "", recv, recv, ClassIdExpr(g, cls));
    return found.proto;
}

static const char* OwnLocal(FgGen* g, const char* clsExpr);
static const char* OwnRangeTest(FgGen* g, const char* k);
static bool ForeignPrivate(FgGen* g, const FcProto* p);
/* (OpenCall: what the classes of this module - `own` - or just `rc` run) */
static FgFound OpenMethodOf(FgGen* g, const FcRtClass* rc, bool own, const char* name, int argc) {
    static const FgFound none = {0};
    FgFound one = {0};
    FC_DICT_EACH(g->program->program->classes, e) {
        const FcRtClass* c = (const FcRtClass*)e->value;
        FgFound found;
        if (own ? !ClassIs(c, rc->name) || (Modular && !IsOwnClass(g, c)) : c != rc) continue;
        if (c->isActor || FG_OVERLOADED(c, name, argc) || !VisibleMember(g, c, name, argc)) return none;
        found = FG_FIND(c, name, argc);
        if (!found.proto || found.proto->isStatic || (one.proto && one.proto != found.proto)) return none;
        one = found;
    }
    return one.proto && (one.proto->paramCount != argc || one.proto->refMask != 0 || ForeignPrivate(g, one.proto)) ? none : one;
}
/* A call by name in code that others extend (a library; a program with linkage shared) finds the same method on nearly every object: the one that all classes known here
 * run - an object of a class of this module, a comparison with the numbers of its classes, for they stand in a row -, or that of just the class `rc`, where another
 * module has it (`List`). A class derived elsewhere may override it, also a private one: its objects are none of these. The function that asks this first and is the
 * dispatcher otherwise (one for all places, with the arguments of the dispatcher: a test at each place made the code of the ui library 8 % larger); NULL: the
 * dispatcher alone. */
struct FgOpenCall { const char* fn; const char* name; int argc; const char* target; const FcRtClass* rc; bool own, readsOnly; };
static const char* OpenCall(FgGen* g, const FcRtClass* rc, const char* name, int argc, FgFunc* from) {
    bool own = !Modular || IsOwnClass(g, rc);
    const char* key;
    const char* fn;
    FgFound* found;
    FgFunc* target;
    if (!(LibraryRole || g->openWorld) || g->plugin || OwnMethodIdKind(name, argc) != 0) return NULL;
    key = fcFmt(FG_TMP, "%s\x01%s\x01%d", rc->name, name, argc);
    if (!(found = (FgFound*)fcDictGet(g->openMethods, key))) {   /* (the classes of the program stand: looked for once) */
        FgFound one = OpenMethodOf(g, rc, own, name, argc);
        fgPermIn(g);
        found = (FgFound*)fcAlloc(g->c, sizeof *found);
        *found = one;
        fcDictPut(g->openMethods, fcStr(g->c, key), found);
        fgPermOut(g);
    }
    if (!found->proto || (RestrictedMethodName(g, name) && !AccessAllowed(from->chunk->ownerClass, found->grants, found->access))) return NULL;
    target = GetFunc(g, found->proto, FK_Method, 0);
    fn = fcFmt(FG_TMP, "%so%s%s%s", Px, target->name, own ? "" : "_", own ? "" : Mangle(g, rc->name));
    if (!fcDictHas(g->openCalls, fn)) {
        struct FgOpenCall* x;
        if (!own) RegisterClass(g, rc->name);
        fgPermIn(g);
        x = (struct FgOpenCall*)fcAlloc(g->c, sizeof *x);
        x->fn = fcStr(g->c, fn); x->name = fcStr(g->c, name); x->argc = argc; x->target = fcStr(g->c, target->name); x->readsOnly = found->proto->readsOnly;
        x->rc = rc; x->own = own;
        fcDictPut(g->openCalls, x->fn, x);
        fgPermOut(g);
    }
    return ((struct FgOpenCall*)fcDictGet(g->openCalls, fn))->fn;
}
static const char* DispatcherParams(FgGen* g, const char* name, int argc);
static const char* DispatchTail(FgGen* g, const char* name, int argc, const char* list, const char* caller);
/* the functions of OpenCall: their prototypes, their code */
static const char* OpenCallPrototypes(FgGen* g) {
    FcBuf sb = {0};
    fcBufStr(&sb, "");
    FC_DICT_EACH(g->openCalls, e) {
        const struct FgOpenCall* x = (const struct FgOpenCall*)e->value;
        fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static Value %s(%s);\n", x->fn, DispatcherParams(g, x->name, x->argc));
    }
    return fcBufDone(g->c, &sb);
}
static const char* OpenCallCode(FgGen* g, const struct FgOpenCall* x) {
    const char* cls = "objLive(self)->cls";
    const char* test = !x->own ? fcFmt(g->c, "%s == %s", cls, ClassIdExpr(g, RegisterClass(g, x->rc->name))) : Modular ? OwnRangeTest(g, OwnLocal(g, cls)) : fcFmt(g->c, "%s < FIRE_PROG_END", cls);
    FcBuf args = {0};
    int i;
    fcBufStr(&args, "");
    for (i = 0; i < x->argc; i++) fcBufFmt(&args, ", a%d", i);
    return fcFmt(g->c, "FIRE_MAYBE_UNUSED static Value %s(%s)\n{\n    if (FIRE_LIKELY(self.kind == K_Class && leafAlive(self) && %s)%s) return %s(self%s);\n    return %s(self%s%s);\n}\n",
        x->fn, DispatcherParams(g, x->name, x->argc), test, g->usesThreads && !x->readsOnly ? " && !(FIRE_UNLIKELY(g_isThread) && callsGlobals(self))" : "",
        x->target, args.p, CallFn(g, x->name, x->argc, "call_"), args.p, DispatchTail(g, x->name, x->argc, "list", "caller"));
}

/* ---- numbers through a dispatcher (docs/spec/NATIVE_BACKEND.md, "Zahlen durch einen Verteiler") ----
 * A call of a method that several classes have (an interface, a method that may be overridden) with plain numbers: the methods known here have C bodies with C numbers
 * (CAbiOf) or get copies for them (NumberCopy). The function for one receiver type, name and kinds of the arguments asks the class of the object and calls the C body;
 * any other object - of a class of another module, an actor, one a thread borrows - goes to the dispatcher with Values, as before. */
static bool fgCAbiActive(const FgCAbi* a);
static const char* CTypeOf(int type);
static const char* CNumberOf(FgGen* g, int type, const char* value);
static bool DispatchNeedsList(FgGen* g, const char* name, int argc);
static bool DispatchHasCaller(FgGen* g, const char* name);
struct FgNumberCall { const char* fn; const char* name; int argc; const char* type; int argTypes[16]; int ret; const char* caller; };
typedef struct FgNumberTarget { const char* test; const char* ids; FcProto* proto; FgFunc* callee; } FgNumberTarget;
#define NumberCallTargets 12
static int NumberCallType(int type) { return BaseKindOfType(type) == KindWord && (type & (TypeNone | NullableBit)) == 0 ? TypeOf(KindWord, 0) : NumberCopyType(type); }
/* The C body `f` has for these arguments, NULL: none */
static FgFunc* NumberCallee(FgGen* g, FgFunc* f, const int* argTypes, int argc, bool copies) {
    FgCAbi* abi = CAbiOf(g, f);
    int i;
    for (i = 0; abi && copies && i < argc && i < abi->paramCount; i++) if (abi->paramType[i] == 0 && NumberCopyType(argTypes[i]) != 0) break;
    if (copies && (!abi || (i < argc && i < abi->paramCount))) {   /* (no C body, or one that takes a number of this call as a Value) */
        const char* owner;
        int place;
        FgFunc* copy = NumberCopy(g, f, argTypes, argc, &owner, &place);
        if (copy && !owner) { f = copy; abi = CAbiOf(g, f); }
    }
    if (!abi || abi->paramCount != argc) return NULL;
    for (i = 0; i < argc; i++) {
        int want = abi->paramType[i], has = argTypes[i];
        if (want == 0) continue;
        if (has == 0 || UnitOfType(want) != UnitOfType(has) || !(KindOfType(want) == KindOfType(has) || (KindOfType(want) == KindFloat && KindOfType(has) == KindInt))) return NULL;
    }
    return f;
}
/* The methods with C bodies the objects of the type (a class or an interface) run, each with its classes; `may`: the class whose code calls */
static FcList* NumberTargets(FgGen* g, const char* type, const char* name, int argc, const int* argTypes, const FcRtClass* may) {
    FcList* r = fcListNew(g->c);
    FcList* protos = fcListNew(g->c);
    bool restricted = RestrictedMethodName(g, name);
    int i, k;
    for (i = 0; i < g->classList->count; i++) {
        const FgClassInfo* c = (const FgClassInfo*)g->classList->items[i];
        bool own = !Modular || IsOwnClass(g, c->rc);
        FgFound found;
        FgNumberTarget* t = NULL;
        if (!ClassIs(c->rc, type) || (!own && !streq0(c->rc->name, type)) || c->rc->isActor || FG_OVERLOADED(c->rc, name, argc) || !VisibleMember(g, c->rc, name, argc)) continue;
        found = FG_FIND(c->rc, name, argc);
        if (!found.proto || found.proto->isStatic || found.proto->paramCount != argc || found.proto->refMask != 0 || found.proto->specializations || ForeignPrivate(g, found.proto)) continue;
        if (restricted && !AccessAllowed(may, found.grants, found.access)) continue;
        for (k = 0; k < r->count; k++) if (own && ((FgNumberTarget*)r->items[k])->proto == found.proto && ((FgNumberTarget*)r->items[k])->ids) t = (FgNumberTarget*)r->items[k];
        if (!t) {
            if (r->count >= NumberCallTargets) continue;
            t = (FgNumberTarget*)fcAlloc(g->c, sizeof *t);
            t->proto = found.proto;
            if (!own) t->test = ClassIdExpr(g, c);
            fcListAdd(g->c, r, t);
            for (k = 0; k < protos->count && protos->items[k] != (void*)found.proto; k++) { }
            if (k == protos->count) fcListAdd(g->c, protos, found.proto);
        }
        if (own) t->ids = fcFmt(g->c, "%scase %d: ", t->ids ? t->ids : "", c->id);
    }
    for (i = 0, k = 0; i < r->count; i++) {
        FgNumberTarget* t = (FgNumberTarget*)r->items[i];
        if ((t->callee = NumberCallee(g, GetFunc(g, t->proto, FK_Method, 0), argTypes, argc, protos->count <= NumberCopiesPerFunction)) != NULL) r->items[k++] = t;
    }
    r->count = k;
    return r;
}
/* The function for a call of `name` with arguments of these types on a `type`; NULL: no method known here takes or gives a C number. `result`: the type of what the call
 * gives - a plain number comes back as a C number (`*ret`, 0: a Value). */
static const char* NumberCall(FgGen* g, const char* type, const char* name, int argc, const int* types, int result, FgFunc* from, int* ret) {
    int argTypes[16], i;
    const FcRtClass* may = from->chunk->ownerClass;
    FcList* targets;
    FcBuf b = {0};
    const char* fn;
    bool gains = false;
    *ret = 0;
    if (!ScalarsOn || g->program->optimize != 0 || argc > 16 || OwnMethodIdKind(name, argc) != 0) return NULL;
    for (i = 0; i < argc; i++) argTypes[i] = NumberCallType(types[i]);
    targets = NumberTargets(g, type, name, argc, argTypes, may);
    for (i = 0; i < targets->count && !gains; i++) gains = fgCAbiActive(CAbiOf(g, ((FgNumberTarget*)targets->items[i])->callee));
    if (!gains) return NULL;
    *ret = result == TypeUnknown || (result & TypeNone) != 0 ? 0 : NumberCallType(result);
    fcBufFmt(&b, "%sn_%s_%s_%d", Px, Mangle(g, type), Mangle(g, name), argc);
    for (i = 0; i < argc; i++) if (argTypes[i] != 0) fcBufFmt(&b, "_%d%c%d", i, KindOfType(argTypes[i]) == KindFloat ? 'f' : KindOfType(argTypes[i]) == KindBool ? 'b' : KindOfType(argTypes[i]) == KindWord ? 'w' : 'i', UnitOfType(argTypes[i]));
    if (*ret != 0) fcBufFmt(&b, "_r%d_%d", KindOfType(*ret), UnitOfType(*ret));
    if (may && RestrictedMethodName(g, name)) fcBufFmt(&b, "_of_%s", Mangle(g, may->name));
    fn = fcBufDone(g->c, &b);
    if (!fcDictHas(g->numberCalls, fn)) {
        struct FgNumberCall* x;
        fgPermIn(g);
        x = (struct FgNumberCall*)fcAlloc(g->c, sizeof *x);
        x->fn = fcStr(g->c, fn); x->name = fcStr(g->c, name); x->argc = argc; x->type = fcStr(g->c, type); x->ret = *ret;
        x->caller = may && RestrictedMethodName(g, name) ? fcStr(g->c, may->name) : NULL;
        memcpy(x->argTypes, argTypes, sizeof argTypes);
        fcDictPut(g->numberCalls, x->fn, x);
        fgPermOut(g);
    }
    return fn;
}
static const char* NumberCallSignature(FgGen* g, const struct FgNumberCall* x, const char* storage, const char* suffix) {
    FcBuf b = {0};
    int i;
    fcBufFmt(&b, "%s static %s %s%s(Value self", storage, x->ret != 0 ? CTypeOf(x->ret) : "Value", x->fn, suffix);
    for (i = 0; i < x->argc; i++) fcBufFmt(&b, ", %s a%d", x->argTypes[i] != 0 ? CTypeOf(x->argTypes[i]) : "Value", i);
    if (DispatchNeedsList(g, x->name, x->argc)) fcBufStr(&b, ", OwnList* list");
    if (DispatchHasCaller(g, x->name)) fcBufStr(&b, ", uint32_t caller");
    fcBufStr(&b, ")");
    return fcBufDone(g->c, &b);
}
static const char* NumberCallPrototypes(FgGen* g) {
    FcBuf sb = {0};
    fcBufStr(&sb, "");
    FC_DICT_EACH(g->numberCalls, e) fcBufFmt(&sb, "%s;\n", NumberCallSignature(g, (const struct FgNumberCall*)e->value, "FIRE_MAYBE_UNUSED", ""));
    return fcBufDone(g->c, &sb);
}
static const char* NumberCallCode(FgGen* g, const struct FgNumberCall* x) {
    FcBuf sb = {0};
    FcBuf boxed = {0};
    FcBuf cases = {0};
    FcBuf tests = {0};
    FcList* targets = NumberTargets(g, x->type, x->name, x->argc, x->argTypes, x->caller ? fgClassOf(g, x->caller) : NULL);
    const char* slow;
    bool readsOnly = true;
    int i, k;
    fcBufStr(&boxed, ""); fcBufStr(&cases, ""); fcBufStr(&tests, "");
    for (i = 0; i < x->argc; i++) {
        const char* a = fcFmt(g->c, "a%d", i);
        fcBufFmt(&boxed, ", %s", x->argTypes[i] != 0 ? ScalarValueOf(g, KindOfType(x->argTypes[i]), UnitOfType(x->argTypes[i]), a) : a);
    }
    for (i = 0; i < targets->count; i++) {
        const FgNumberTarget* t = (const FgNumberTarget*)targets->items[i];
        FgCAbi* abi = CAbiOf(g, t->callee);
        FcBuf args = {0};
        const char* call;
        if (!abi) continue;
        fcBufStr(&args, "self");
        for (k = 0; k < x->argc; k++) {
            const char* a = fcFmt(g->c, "a%d", k);
            fcBufFmt(&args, ", %s", abi->paramType[k] == 0 && x->argTypes[k] != 0 ? ScalarValueOf(g, KindOfType(x->argTypes[k]), UnitOfType(x->argTypes[k]), a) : a);
        }
        call = fcFmt(g->c, "%s(%s)", CName(g, t->callee), fcBufDone(g->c, &args));
        if (x->ret != 0 && abi->retType != 0 && KindOfType(abi->retType) != KindOfType(x->ret)) continue;   /* (cannot be: the dispatcher does it) */
        if (x->ret != 0 && abi->retType == 0) call = CNumberOf(g, x->ret, call);
        else if (x->ret == 0 && abi->retType != 0) call = ScalarValueOf(g, KindOfType(abi->retType), UnitOfType(abi->retType), call);
        if (!t->proto->readsOnly) readsOnly = false;
        if (t->ids) fcBufFmt(&cases, "%sreturn %s; ", t->ids, call);
        else fcBufFmt(&tests, "        if (objLive(self)->cls == %s) return %s;\n", t->test, call);
    }
    slow = fcFmt(g->c, "%s(self%s%s)", CallFn(g, x->name, x->argc, "call_"), fcBufDone(g->c, &boxed), DispatchTail(g, x->name, x->argc, "list", "caller"));
    if (x->ret != 0) slow = CNumberOf(g, x->ret, slow);
    /* (out of the way, so that the C compiler sees the small part in front of it as one to embed) */
    fcBufFmt(&sb, "%s { return %s; }\n%s\n{\n", NumberCallSignature(g, x, "FIRE_COLD FIRE_MAYBE_UNUSED", "_away"), slow, NumberCallSignature(g, x, "FIRE_MAYBE_UNUSED", ""));
    fcBufFmt(&sb, "    if (FIRE_LIKELY(self.kind == K_Class && leafAlive(self)%s%s)) {\n", g->usesThreads && !readsOnly ? " && !(FIRE_UNLIKELY(g_isThread) && callsGlobals(self))" : "",
        g->usesActors ? " && !(asObj(self)->h.flags & 8)" : "");
    if (cases.len) fcBufFmt(&sb, "        switch (%s) { %sdefault: break; }\n", OwnLocal(g, "objLive(self)->cls"), cases.p);
    if (tests.len) fcBufStr(&sb, tests.p);
    fcBufFmt(&sb, "    }\n    return %s_away(self", x->fn);
    for (i = 0; i < x->argc; i++) fcBufFmt(&sb, ", a%d", i);
    fcBufFmt(&sb, "%s);\n}\n", DispatchTail(g, x->name, x->argc, "list", "caller"));
    fcBufFree(&cases); fcBufFree(&tests);
    return fcBufDone(g->c, &sb);
}

/* What a probe can watch, as far as the code says */
typedef struct FgProbeTarget { const FcRtClass* cls; const char* member; } FgProbeTarget;
static void NoteProbeTarget(FgGen* g, const FcRtClass* cls, const char* member) {
    const char* key = fcFmt(g->c, "%p\x01%s", (const void*)cls, member ? member : "\x02");
    FgProbeTarget* t;
    if (fcDictHas(g->probeTargets, key)) return;
    fgPermIn(g);
    t = (FgProbeTarget*)fcAlloc(g->c, sizeof *t);
    t->cls = cls; t->member = fcStr(g->c, member);
    fcDictPut(g->probeTargets, key, t);
    fgPermOut(g);
    g->version++;
}
static void NoteProbeAnything(FgGen* g) { if (!g->probeAnything) { g->probeAnything = true; g->version++; } }

static FcList* ComputedSources(FgGen* g, const FcRtClass* rc, const char* name);
static bool fgRelated(const FcRtClass* a, const FcRtClass* b) {
    const FcRtClass* c;
    for (c = a; c; c = c->base) if (c == b) return true;
    for (c = b; c; c = c->base) if (c == a) return true;
    return false;
}
/* Can a write of the member `name` of an object of the class `rc` (NULL: not known) reach a probe? */
static bool MayBeProbed(FgGen* g, const FcRtClass* rc, const char* name) {
    if (!g->usesProbes) return false;
    if (g->probeAnything || !rc || Modular || g->separate || g->openWorld || g->dll || LibraryRole) return true;
    FC_DICT_EACH(g->probeTargets, e) {
        FgProbeTarget* t = (FgProbeTarget*)e->value;
        FcList* sources;
        if (t->cls && !fgRelated(t->cls, rc)) continue;
        if (!t->member || streq0(t->member, name)) return true;
        if ((sources = ComputedSources(g, t->cls ? t->cls : rc, t->member)) != NULL && fcListHasStr(sources, name)) return true;
    }
    return false;
}

/* The one accessor of the property `name` that every object an `rc` can be runs, when the code of `from` may use it on each of them; NULL otherwise. */
static FcProto* DirectAccessor(FgGen* g, const FcRtClass* rc, const char* name, bool setter, FgFunc* from) {
    const char* method;
    int argc = setter ? 1 : 0, i;
    bool restricted;
    FcProto* proto = NULL;
    FcList* inst;
    if (LibraryRole || g->openWorld || g->usesThreads || g->usesActors) return NULL;
    method = fcFmt(g->c, "%s%s", setter ? "set_" : "get_", name);
    restricted = RestrictedMethodName(g, method);
    inst = InstancesOf(g, rc);
    for (i = 0; i < inst->count; i++) {
        FgClassInfo* c = (FgClassInfo*)inst->items[i];
        FgFound found;
        if (fgHasField(g, c->rc, name) || FG_OVERLOADED(c->rc, method, argc)) return NULL;
        found = FG_FIND(c->rc, method, argc);
        if (!found.proto || found.proto->isStatic || (proto && proto != found.proto)) return NULL;
        if (restricted && CheckAccess && !AccessAllowed(from->chunk->ownerClass, found.grants, found.access)) return NULL;
        proto = found.proto;
    }
    return proto;
}

/* The start of the name of a helper of `foreach` (feb_<n>, fen_<n>, fea_<n>, ForeachHelpers): each module counts its own, one file may hold several modules. */
static const char* ForeachName(FgGen* g, char which) { return Modular ? fcFmt(g->c, "%s_fe%c_", ModId(g), which) : fcFmt(g->c, "fe%c_", which); }

/* Modules: a property whose getter only gives a packed number of the object back (`Count`), of an object of exactly the class `rc` - the number, read at the place
 * (`o`: the C of the Obj*); NULL: another property. The layout of a class is the same for every module (RawTypeAt). */
static const char* PackedPropertyRead(FgGen* g, const FcRtClass* rc, const char* name, FgFunc* from, const char* o) {
    const char* method = fcFmt(g->c, "get_%s", name);
    FgFound found;
    FgCode code;
    const char* field;
    int i, index;
    if (!Modular || fgDebugBuild(g) || fgHasField(g, rc, name) || FG_OVERLOADED(rc, method, 0)) return NULL;
    found = FG_FIND(rc, method, 0);
    if (!found.proto || found.proto->isStatic || (CheckAccess && !AccessAllowed(from->chunk->ownerClass, found.grants, found.access))) return NULL;
    code = fgDecodedOf(g, found.proto->chunk);
    if (code.n < 3 || code.p[0].op != OP_LoadThis || code.p[1].op != OP_GetField) return NULL;
    for (i = 2; i < code.n && code.p[i].op == OP_GuardTop; i++) { }
    if (i == code.n || code.p[i].op != OP_Return) return NULL;
    field = fgConstStr(found.proto->chunk, code.p[1].a[0]);
    index = fgFieldIndexOf(g, rc, field);
    if (index < 0 || RawTypeAt(g, rc, index) == 0) return NULL;
    return FieldRead(g, rc, index, o);
}

/* May the code of `from` call the method `name(argc)` on an object of class `rc` (every overload the values can pick)? */
static bool MethodAllowedOn(FgGen* g, const FcRtClass* rc, const char* name, int argc, FgFunc* from) {
    FgFound found;
    if (!RestrictedMethodName(g, name)) return true;
    if (FG_OVERLOADED(rc, name, argc)) {
        FgCands* set = fgCandidates(g->c, g->rtCands, rc, name, argc);
        int i;
        for (i = 0; i < set->count; i++) if (!AccessAllowed(from->chunk->ownerClass, set->grants[i], fgAccessOf(set->protos[i]))) return false;
        return true;
    }
    found = FG_FIND(rc, name, argc);
    return !found.proto || AccessAllowed(from->chunk->ownerClass, found.grants, found.access);
}

/* ---- the static types of fields ---- */
static int DeclaredValueType(FgGen* g, int declared, const char* demand);
static int ClassArrType(FgGen* g, const char* text);
static const FcRtClass* DeclaredClass(FgGen* g, const char* spec);

/* The kind of buffer a field is declared as (BufBytes, BufWords - one rank), 0: none. */
static int BufferFieldOf(const FcRtClass* rc, const char* name) {
    for (; rc; rc = rc->base) {
        FcFieldInfo* field = fgOwnField(rc, name);
        if (field) {
            if (field->isStatic) return 0;
            if (streq0(field->typeText, "byte[]") || streq0(field->typeText, "uint8[]")) return BufBytes;
            if (streq0(field->typeText, "word[]")) return BufWords;
            return 0;
        }
    }
    return 0;
}

/* FieldType for an object of the class `of` (NULL: of any class) */
static int FieldTypeIn(FgGen* g, const FcRtClass* of, const char* name) {
    FcList* list;
    int result = INT32_MIN, i;
    if (LibraryRole && !PrivateField(g, of, name)) {   /* (the module of a class derived from it may store through an address: only a number that is packed - what is there is one) */
        int at = of ? fgFieldIndexOf(g, of, name) : -1;
        if (at < 0 || RawTypeAt(g, of, at) == 0) return TypeUnknown;
    }
    if ((HasProperty(g, name) && !of) || (fgFieldAddressTaken(g, name) && !DefinedEverywhere(g, name)) || fgIsLengthName(name) || streq0(name, "littleEndian")) return TypeUnknown;
    list = of ? InstancesOf(g, of) : g->classList;
    for (i = 0; i < list->count; i++) {
        FgClassInfo* cls = (FgClassInfo*)list->items[i];
        int declared, bufferUnit, requiredArray, type;
        if (!fgHasField(g, cls->rc, name)) continue;
        declared = fgFieldRequiredKind(cls->rc, name);
        if (declared == 0 && fgFieldRequiredArray(cls->rc, name) == 0 && (bufferUnit = BufferFieldOf(cls->rc, name)) != 0) {
            int bufType = TypeOf(KindBuf, bufferUnit) | NullableBit;
            if (result != INT32_MIN && result != bufType) return TypeUnknown;
            result = bufType;
            continue;
        }
        if (declared == 0 && (requiredArray = fgFieldRequiredArray(cls->rc, name)) != 0) {
            int arrType;
            const char* elemText;
            if ((requiredArray >> 8) != 1 || fgFieldArrayHasUnit(cls->rc, name) || fgAeTypeOf(requiredArray) == AE_Untyped) return TypeUnknown;
            if (fgAeTypeOf(requiredArray) != AE_Class) arrType = TypeOf(KindArr, requiredArray & 0xFF) | NullableBit;
            else if (!(requiredArray & 0x80) && (elemText = fgFieldRequiredArrayType(cls->rc, name)) != NULL && (arrType = ClassArrType(g, elemText)) != -1) {}
            else return TypeUnknown;
            if (result != INT32_MIN && result != arrType) return TypeUnknown;
            result = arrType;
            continue;
        }
        if (declared == 0) {
            const char* required = fgFieldRequiredType(cls->rc, name);
            const FcRtClass* requiredRc;
            int objType;
            if (!required || !(requiredRc = DeclaredClass(g, required))) return TypeUnknown;
            objType = ObjType(g, requiredRc) | NullableBit;
            if (result != INT32_MIN && result != objType) return TypeUnknown;
            result = objType;
            continue;
        }
        type = DeclaredValueType(g, declared, fgFieldRequiredUnit(cls->rc, name));
        if (type == TypeUnknown) return TypeUnknown;
        if (result != INT32_MIN && result != type) return TypeUnknown;
        result = type;
    }
    return result == INT32_MIN ? TypeUnknown : result;
}

/* ---- the guards of declarations ---- */
static const char* HoldsExpr(FgGen* g, const char* value, const FgCond* c);
static const char* TArgOfExpr(FgGen* g, const char* cls, int k, FgOwner owner) {
    const char* key = fcFmt(g->c, "%s\x01%d", cls, k);
    if (!fcDictHas(g->targOfs, key)) { FgNameArgc* na; fgPermIn(g); na = (FgNameArgc*)fcAlloc(g->c, sizeof *na); na->name = fcStr(g->c, cls); na->argc = k; fcDictPut(g->targOfs, key, na); fgPermOut(g); }
    /* (`class extends T[]`: the owner is an array or a buffer, no object - its element type, by the value; the function is TArgTables', ARRAY_EXTENSIONS 4) */
    if (streq0(cls, "$array")) return owner.value ? fcFmt(g->c, "%s(%s)", TArgOfFn(g, cls, k), owner.value) : "((const TArg*)NULL)";
    return fcFmt(g->c, "%s(%s)", TArgOfFn(g, cls, k), owner.obj);
}

/* ---- type arguments through the chain, nested (DECISIONS Nachtrag 19.12.2026 (3)) ---- */
/* The k-th type argument of `cls` - the class, a base class or an interface of the chain of `rc` - as a text in terms of rc's own type arguments ("$j": its
 * j-th; "" `any`; "KeyValuePair<$0,$1>" ...); NULL: `cls` is not in the chain (vmTypeArgFrom of the VM: the same walk). */
static const char* ViewToken(FgGen* g, const FcRtClass* rc, const char* cls, int k) {
    FcList* args = NULL;   /* (NULL: rc's own, "$j" is its j-th) */
    int i;
    for (; rc; rc = rc->base) {
        if (streq0(rc->name, cls)) return !args ? fcFmt(g->c, "$%d", k) : k < args->count ? (const char*)args->items[k] : "";
        for (i = 0; i < rc->interfaces->count; i++)
            if (streq0((const char*)rc->interfaces->items[i], cls)) {
                FcList* texts = rc->interfaceTypeArgs && i < rc->interfaceTypeArgs->count ? (FcList*)rc->interfaceTypeArgs->items[i] : NULL;
                const char* t;
                if (!texts || k >= texts->count) return "";
                t = (const char*)texts->items[k];
                return args ? fcTypeTextSubst(g->c, t, args) : t;
            }
        {
            FcList* next = fcListNew(g->c);
            if (rc->baseTypeArgs)
                for (i = 0; i < rc->baseTypeArgs->count; i++) {
                    const char* t = (const char*)rc->baseTypeArgs->items[i];
                    fcListAdd(g->c, next, (void*)(args ? fcTypeTextSubst(g->c, t, args) : t));
                }
            args = next;
        }
    }
    return NULL;
}
/* The C of a type argument's text: "" and "any" none, a constant one its TArg, `$...` through `dollar` (the type parameters of the code around,
 * of an object, of a TArg), a nested one with them `fireTArgCompose(&ta_List, 1, ...)`. */
typedef FgTArgC (*FgDollarFn)(FgGen* g, const char* token, void* ctx);
/* Is a lambda type with places for type arguments in the text ("lambda/1/...<Dog>": fcLambdaTArgTemplate)? The run time fills it in, also with constant ones */
static bool HasLambdaTemplate(const char* t) {
    while ((t = strstr(t, "lambda/")) != NULL) { t += strcspn(t, "<>,["); if (*t == '<') return true; }
    return false;
}
/* `$k@` (of the call: callTArgs) and `$k@Class` (of the object owner) of the code around (ClassGuard, TArgsExpr) */
typedef struct FgDollarAround { const char* callTArgs; FgOwner owner; bool open; /* (what the call does not know is not checked: fireTArgOr) */ } FgDollarAround;
static FgTArgC DollarAround(FgGen* g, const char* a, void* ctx);
static FgTArgC TokenCExpr(FgGen* g, const char* token, FgDollarFn dollar, void* ctx) {
    FcList* parts;
    FcBuf b = {0};
    const char* lt;
    int i, depth = 0;
    size_t start;
    if (!token || !*token || streq0(token, "any")) return TArgC(NULL);
    if (token[0] == '$') return dollar(g, token, ctx);
    if (!strchr(token, '$') && !HasLambdaTemplate(token)) return TArgC(TArgRef(g, token[0] == '?' ? token + 1 : token));
    if (token[0] == '!' || token[0] == '?') {   /* (`defined T`, `undefined T`: of what T stands for) */
        NoteDefinedTArgs(g);
        if (token[0] == '!' && !g->composesDefined) { g->composesDefined = true; g->version++; }
        return TArgC(fcFmt(g->c, token[0] == '!' ? "fireTArgDefined(%s)" : "targUndefined(%s)", TArgText(TokenCExpr(g, token + 1, dollar, ctx))));
    }
    if (token[0] == '~') return TArgC(fcFmt(g->c, "fireTArgFrozen(%s)", TArgText(TokenCExpr(g, token + 1, dollar, ctx))));   /* (`frozen Pair<T>[]`) */
    if (token[0] == '[') {   /* (`T[]`, `List<T>[]`) */
        bool open = dollar == DollarAround && ((const FgDollarAround*)ctx)->open;
        if (!g->composesArrays) { g->composesArrays = true; g->version++; }
        return TArgC(fcFmt(g->c, "fireTArgArray(%s, %s)", TArgText(TokenCExpr(g, token + 1, dollar, ctx)), open ? "true" : "false"));
    }
    lt = strchr(token, '<');
    parts = fcListNew(g->c);
    for (start = (size_t)(lt - token) + 1, i = (int)start; token[i]; i++) {
        if (token[i] == '<') depth++;
        else if (token[i] == '>') { if (depth == 0) { fcListAdd(g->c, parts, (void*)fcStrN(g->c, token + start, (size_t)i - start)); break; } depth--; }
        else if (token[i] == ',' && depth == 0) { fcListAdd(g->c, parts, (void*)fcStrN(g->c, token + start, (size_t)i - start)); start = (size_t)i + 1; }
    }
    if (fcStartsWith(token, "lambda/")) {
        bool open = dollar == DollarAround && ((const FgDollarAround*)ctx)->open;
        const char* head = fcStrN(g->c, token, (size_t)(lt - token));
        fcBufFmt(&b, "fireTArgLambda(%s, %d, %s, %s, %d", TArgRef(g, fcFmt(g->c, "lambda/%d", atoi(token + 7))), atoi(token + 7), CString(g, fcLambdaTArgTypes(g->c, head)), open ? "true" : "false", parts->count);
    } else {   /* (the template: a TArg "List<any>" of the same number - its objArg reaches them, its asArg, its head and its test are those of the composed one) */
        FcBuf anyText = {0};
        fcBufPut(&anyText, token, (size_t)(lt - token) + 1);
        for (i = 0; i < parts->count; i++) fcBufStr(&anyText, i ? ",any" : "any");
        fcBufChar(&anyText, '>');
        ArrClassId(g, fcDtOfName(g->c, fcStrN(g->c, token, (size_t)(lt - token))));   /* (the arrays of it: fire_arrClassOfComposed) */
        fcBufFmt(&b, "fireTArgCompose(%s, %d", TArgRef(g, fcBufDone(g->c, &anyText)), parts->count);
    }
    for (i = 0; i < parts->count; i++) fcBufFmt(&b, ", %s", TArgText(TokenCExpr(g, (const char*)parts->items[i], dollar, ctx)));
    fcBufChar(&b, ')');
    return TArgC(fcBufDone(g->c, &b));
}
/* `$j` of an object's type arguments (ctx: the C of the Obj*) / of a TArg's (ctx: the C of the const TArg*) */
static FgTArgC DollarOfObj(FgGen* g, const char* token, void* ctx) { const char* o = (const char*)ctx; return TArgC(fcFmt(g->c, "(objTArgs(%s) ? objTArgs(%s)[%d] : NULL)", o, o, atoi(token + 1))); }
static FgTArgC DollarOfTArg(FgGen* g, const char* token, void* ctx) { const char* t = (const char*)ctx; int j = atoi(token + 1); return TArgC(fcFmt(g->c, "(%d < %s->nargs ? %s->args[%d] : NULL)", j, t, t, j)); }
/* "$=int=1;2/0:List": a number with the unit an argument of the call has (fireTArgOfValue; a place: from the top of the stack, then the way into it) */
static const char* ArgumentValue(FgGen* g, int depth);
static const char* TArgOfArguments(FgGen* g, const char* token) {
    const char* eq = strchr(token + 2, '=');
    const char* base = TArgRef(g, fcStrN(g->c, token + 2, (size_t)(eq - token) - 2));
    FcList* places = fgSplit(g->c, eq + 1, ';');
    const char* r = base;
    int i;
    for (i = places->count - 1; i >= 0; i--) {
        const char* place = (const char*)places->items[i];
        const char* path = strchr(place, '/');
        const char* step = path;
        const char* of = "NULL";
        while (step && step[1] == '*') step = strchr(step + 1, '/');
        if (step) {
            const char* at = strchr(step, ':') + 1;
            of = TArgOfFn(g, fcStrN(g->c, at, strcspn(at, "/")), atoi(step + 1));
            TArgOfExpr(g, fcStrN(g->c, at, strcspn(at, "/")), atoi(step + 1), OwnerObj("o"));   /* (the function is written) */
        }
        r = fcFmt(g->c, "fireTArgOfValue(%s, %s, %s, %s, %s)", base, ArgumentValue(g, atoi(place)), CString(g, path ? path : ""), of, r);
    }
    return r;
}
static FgTArgC DollarAround(FgGen* g, const char* a, void* ctx) {
    FgDollarAround* d = (FgDollarAround*)ctx;
    const char* unknown = d->open ? "&g_targOpen" : NULL;
    if (a[1] == '=') return TArgC(TArgOfArguments(g, a));
    if (a[strlen(a) - 1] == '@') return TArgC(!d->callTArgs ? unknown : fcFmt(g->c, d->open ? "fireTArgOr(%s ? %s[%d] : NULL)" : "(%s ? %s[%d] : NULL)", d->callTArgs, d->callTArgs, atoi(a + 1)));
    if (d->owner.obj && strchr(a, '@')) { int at = fgIndexOf(a, '@'); return TArgC(TArgOfExpr(g, a + at + 1, atoi(a + 1), d->owner)); }
    return TArgC(unknown);   /* (static code: no object that knows it) */
}
/* The class (or interface) name at the head of a type argument's text ("List<int>": "List"); NULL: no class or interface of the program */
static bool fgIsInterfaceName(FgGen* g, const char* name) {
    FC_DICT_EACH(g->program->program->classes, e) if (fcListHasStr(((FcRtClass*)e->value)->interfaces, name)) return true;
    return false;
}
static const char* TArgHeadOf(FgGen* g, const char* text) {
    const char* lt = strchr(text = fgPlainTArgText(text), '<');
    const char* head = lt ? fcStrN(g->c, text, (size_t)(lt - text)) : text;
    if (fgClassOf(g, head) || (lt && fgIsInterfaceName(g, head))) return head;
    return NULL;
}

/* The check of a declaration with a class, an interface or a constrained type parameter (a parameter, a field) */
/* the TArg expression of the type parameter a declaration names, in the code around it (NULL: none, or not known here) */
static const char* TypeArgOfSpec(FgGen* g, FgSpec* parsed, FgOwner owner, const char* callTArgs) {
    int k = parsed->typeParamIndex;
    if (k < 0) return NULL;
    if (*parsed->typeParamClass) return owner.obj ? TArgOfExpr(g, parsed->typeParamClass, k, owner) : NULL;
    return callTArgs ? fcFmt(g->c, "(%s ? %s[%d] : NULL)", callTArgs, callTArgs, k) : NULL;
}
static const char* ClassGuard(FgGen* g, const char* value, const char* spec, FgWhat what, FgOwner owner, const char* callTArgs, const char* afterText) {
    FgSpec* parsed = FG_SPEC(spec);
    const char* altCheck = "";
    const char* fitsText = NULL;   /* (the test that the value is of the declared class: the check of the type arguments runs only then) */
    const char* undefCheck;
    const FcRtClass* genericRc;
    const char* typeArg;
    const char* param;
    const char* unlessUndef;
    const char* ifUndef;
    const char* fresh;
    int k;
    if (!afterText) afterText = "";
    undefCheck = parsed->nonNull ? fcFmt(g->c, "if (FIRE_UNLIKELY(%s.kind == K_Undefined)) guardClassFailed(%s, %s, %s); ", value, value, CString(g, parsed->display), what.c) : "";
    if (parsed->altCount > 0) {
        FcBuf fits = {0};
        int a, i;
        bool kindOnly = false;   /* (`class`, `Exception`: the test looks only at the kind - a destroyed object would pass it) */
        bool anyAlt = false;
        for (a = 0; a < parsed->altCount; a++) {
            if (a) fcBufStr(&fits, " || ");
            fcBufChar(&fits, '(');
            for (i = 0; i < parsed->alts[a].count; i++) {
                const FgCond* cd = parsed->alts[a].conds[i];
                if (i) fcBufStr(&fits, " && ");
                fcBufStr(&fits, HoldsExpr(g, value, cd));
                if (!cd->isUnit && (streq0(cd->name, "class") || streq0(cd->name, "Exception"))) kindOnly = true;
                if (!cd->isUnit && (streq0(cd->name, "any") || !cd->name[0])) anyAlt = true;
            }
            fcBufChar(&fits, ')');
        }
        fitsText = fcBufDone(g->c, &fits);
        /* (SPEC 2.5: a destroyed object given to a declaration with a type is the DestroyedException, like `x is of Dog` - its class is not known any more;
         * the test of a class is false for it, so the check costs nothing on the way that fits) */
        if (anyAlt)
            altCheck = fcFmt(g->c, "if (FIRE_UNLIKELY(%s.kind != K_Undefined && (%s.kind != K_Class || leafAlive(%s)) && !(%s))) guardClassFailed(%s, %s, %s);",
                value, value, value, fitsText, value, CString(g, parsed->display), what.c);
        else
            altCheck = fcFmt(g->c, "if (FIRE_UNLIKELY(%s.kind != K_Undefined && !(%s%s))) { if (%s.kind == K_Class && !leafAlive(%s)) %s; else guardClassFailed(%s, %s, %s); }",
                value, fitsText, kindOnly ? fcFmt(g->c, " && (%s.kind != K_Class || leafAlive(%s))", value, value) : "", value, value,
                g->deadPasses ? "(void)0" : fcFmt(g->c, "destroyedError(%s)", value), value, CString(g, parsed->display), what.c);
    }
    altCheck = fcFmt(g->c, "%s%s", undefCheck, altCheck);
    /* (DECISIONS D10; the raw form - no type argument, `th_` NULL - is no `List<int>`: Nachtrag 19.12.2026, option 1. The check runs only for an object of the
     * declared class (`fitsText`) - its chain reaches it, so a NULL is its raw form, not a type argument that is not known; another object is the error of the
     * class above) */
    /* (an interface the same way - the type arguments its class gives it, DECISIONS Nachtrag 19.12.2026 (3) -, and nested: targFits compares a `List<List<int>>`
     * with a `List<List<any>>` to the end) */
    genericRc = NULL;
    if (parsed->typeParamIndex < 0 && parsed->typeArgs && ((genericRc = DeclaredClass(g, spec)) != NULL || (fgSpecSingleName(parsed) && fgIsInterfaceName(g, fgSpecSingleName(parsed))))) {
        FcList* wanted = fcListNew(g->c);
        bool anyKnown = false;
        const char* declaredName = genericRc ? genericRc->name : fgSpecSingleName(parsed);
        FgDollarAround around;
        int i;
        around.open = false; around.callTArgs = callTArgs; around.owner = owner;
        for (i = 0; i < parsed->typeArgs->count; i++) {
            /* (`any` written in the declaration: FIRE_TARG_ANY - only `any` fits it; NULL is a type argument that is not known here, not checked) */
            const char* w = streq0((const char*)parsed->typeArgs->items[i], "any") ? "FIRE_TARG_ANY" : (around.open = *(const char*)parsed->typeArgs->items[i] != '$', TokenCExpr(g, (const char*)parsed->typeArgs->items[i], DollarAround, &around).c);
            fcListAdd(g->c, wanted, (void*)w);
            if (w) anyKnown = true;
        }
        if (anyKnown) {
            FcBuf fill = {0};
            const char* variance = fgVarianceText(g, declaredName);
            fcBufStr(&fill, "");
            for (k = 0; k < wanted->count; k++) fcBufFmt(&fill, " tw_[%d] = %s; th_[%d] = %s;", k, OrNull((const char*)wanted->items[k]), k, TArgOfExpr(g, declaredName, k, OwnerIn(g, value)));
            /* (an array, a buffer, a string where an IEnumerable<T> or an IReadOnlyList<T> is declared: its element type - TYPING 4.8) */
            if (!genericRc && fgIsEnumView(g, declaredName) && wanted->count == 1 && wanted->items[0])
                altCheck = fcFmt(g->c, "%s if ((%s.kind == K_Array || %s.kind == K_Buffer || %s.kind == K_String) && FIRE_UNLIKELY(!fireEnumFitsTA(%s, %s))) guardEnumTAFailed(%s, %s, %s, %s);",
                    altCheck, value, value, value, value, (const char*)wanted->items[0], value, CString(g, parsed->display), (const char*)wanted->items[0], what.c);
            /* (by the variance the interface declares: '+' `out T`, '-' `in T`, invariant otherwise - TYPING 3) */
            altCheck = fcFmt(g->c, "%s if (%s.kind == K_Class && leafAlive(%s)%s) { const TArg* tw_[%d]; const TArg* th_[%d]; int ti_;%s for (ti_ = 0; ti_ < %d; ti_++) if (FIRE_UNLIKELY(tw_[ti_] != NULL && tw_[ti_] != th_[ti_] && !targFitsVar(tw_[ti_], th_[ti_], %d, %s[ti_], 0))) { %s; break; } }",
                altCheck, value, value, fitsText ? fcFmt(g->c, " && (%s)", fitsText) : "", wanted->count, wanted->count, fcBufDone(g->c, &fill), wanted->count,
                /* (per module: with modules the texts count - a `Dictionary<string, string>` of the program in a field of a library) */
                Modular ? 1 : 0, CString(g, variance ? variance : fcFmt(g->c, "%.*s", wanted->count, "================")),
                genericRc ? fcFmt(g->c, "guardTypeArgsFailed(%s, tw_, th_, %d, %s)", CString(g, parsed->display), wanted->count, what.c)
                          : fcFmt(g->c, "guardIfaceTypeArgsFailed(%s, %s, tw_, th_, %d, %s)", value, CString(g, parsed->display), wanted->count, what.c));
        }
    }
    if (parsed->typeParamIndex < 0) return altCheck;
    typeArg = TypeArgOfSpec(g, parsed, owner, callTArgs);
    if (!typeArg) return altCheck;
    param = (const char*)fgSplit(g->c, parsed->display, ' ')->items[0];
    /* (`T` = `defined int[]`: an argument made for this call becomes it - a program that knows no such type argument has no check for it) */
    fresh = g->guardOwn && (g->definedTArgs || Modular) ? fcFmt(g->c, "if (!fitsTArgFresh(%s, tga, %s)) ", value, g->guardOwn) : "";
    ifUndef = parsed->nonNull ? fcFmt(g->c, "%s.kind == K_Undefined || ", value) : "";   /* (`defined T`: whatever `T` is) */
    unlessUndef = parsed->mayUndef ? fcFmt(g->c, " && %s.kind != K_Undefined", value) : "";   /* (`undefined T`) */
    /* (a parameter or a variable of a type parameter whose type argument is a class: a destroyed object is the DestroyedException; a field or a return value
     * of it keeps and hands out what a generic container holds - an element destroyed after it went in passes, like in the VM's vmGuardDead) */
    if (!what.keeps || *fresh)
        return fcFmt(g->c, "{ const TArg* tga = %s; if (tga%s) { if (FIRE_UNLIKELY(%s!fitsTArgLive(&%s, tga))) { if (%s.kind == K_Class && !leafAlive(%s)) destroyedError(%s); else if (!strcmp(targPlain(tga)->display, \"string\") && %s.kind != K_Undefined) { Value o_ = %s; %s = guardStr(%s);%s (void)o_; } else %sguardTArgFailed(%s, %s, tga, %s); } }%s }",
            typeArg, unlessUndef, ifUndef, value, value, value, value, value, value, value, value, afterText, fresh, value, CString(g, param), what.c, *altCheck ? fcFmt(g->c, " else { %s }", altCheck) : "");
    return fcFmt(g->c, "{ const TArg* tga = %s; if (tga%s) { if (FIRE_UNLIKELY(%s!fitsTArg(&%s, tga))) { if (!strcmp(targPlain(tga)->display, \"string\") && %s.kind != K_Undefined) { Value o_ = %s; %s = guardStr(%s);%s (void)o_; } else guardTArgFailed(%s, %s, tga, %s); } }%s }",
        typeArg, unlessUndef, ifUndef, value, value, value, value, value, afterText, value, CString(g, param), what.c, *altCheck ? fcFmt(g->c, " else { %s }", altCheck) : "");
}

/* The C++ test of one condition of a declaration (or of a type argument) on `value`. */
static bool fgIsArrayText(const char* t) { size_t n = t ? strlen(t) : 0; return n > 2 && t[n - 1] == ']' && t[n - 2] == '['; }
static bool ArrayOfTypeArg(FgGen* g, const char* typeArg, int* elem, const char** text);
static const char* TypeArrayUnitArgsOf(FgGen* g, const char* demand, int elemCode);
/* the operands of TypeArray for an array of the type argument as the element of an array type: also the buffers `byte[]`, `word[]` */
static bool ArrayOperandsOfTypeArg(FgGen* g, const char* typeArg, int* elem, const char** text) {
    *text = NULL;
    if (streq0(typeArg, "byte")) { *elem = AE_U8; return true; }
    if (streq0(typeArg, "word")) { *elem = AE_Word; return true; }
    {   /* (with a unit, "float:m[]": the demand of the TypeArray) */
        const char* demand;
        const char* colon = typeArg ? strchr(typeArg, ':') : NULL;
        if (colon && fgNumberDemand(g->c, typeArg, NULL, &demand)) {
            const char* none;
            if (!ArrayOfTypeArg(g, fcStrN(g->c, typeArg, (size_t)(colon - typeArg)), elem, &none)) return false;
            *text = demand;
            return true;
        }
    }
    return ArrayOfTypeArg(g, typeArg, elem, text);
}
static void fgLamUnit(FgGen* g, const char* sig);
static const char* fgLamTypesText(FgGen* g, const char* text, void (*tparam)(void* ctx, const char* alt, FcBuf* out), void* ctx);
static const char* HoldsExpr(FgGen* g, const char* value, const FgCond* c) {
    int lambdaParams;
    const char* enumerable;
    if (c->isUnit) return fcFmt(g->c, "((%s.kind == K_Int || %s.kind == K_Float) && unitCompatible(unitOf(%s), %s))", value, value, value, UnitC(g, UnitId(g, c->unit)));
    if (c->isByte) return fcFmt(g->c, "(%s.kind == K_Int && %s.reserved == 0 && fire_intFitsWidth(%s.i, 8, true))", value, value, value);
    if (streq0(c->name, "int")) return fcFmt(g->c, "(%s.kind == K_Int && %s.reserved == 0)", value, value);
    if (streq0(c->name, "lambda")) return fcFmt(g->c, "%s.kind == K_Lambda", value);
    if (streq0(c->name, "float")) return fcFmt(g->c, "%s.kind == K_Float", value);
    if (streq0(c->name, "bool")) return fcFmt(g->c, "%s.kind == K_Bool", value);
    if (streq0(c->name, "char")) return fcFmt(g->c, "%s.kind == K_Char", value);
    if (streq0(c->name, "word")) return fcFmt(g->c, "%s.kind == K_Word", value);
    if (streq0(c->name, "string")) return fcFmt(g->c, "%s.kind == K_String", value);
    /* (a declaration `class` takes an object, an array and a buffer - TYPING 2; `is of class` the same, DECISIONS Nachtrag 21.12.2026) */
    if (streq0(c->name, "class")) return fcFmt(g->c, "(%s.kind == K_Class || %s.kind == K_Array || %s.kind == K_Buffer)", value, value, value);
    if (streq0(c->name, "Exception")) return fcFmt(g->c, "%s.kind == K_Class", value);
    if ((lambdaParams = fgLambdaParamsOf(c->name)) >= 0) {   /* (a lambda type: the number of its parameters, and its types where the text carries them) */
        const char* types = fcLambdaTArgTypes(g->c, c->name);
        if (types) return fcFmt(g->c, "(%s.kind == K_Lambda && lamOf(%s)->nparams == %du && lambdaTypesFit(%s, %s, NULL, NULL, NULL, NULL))", value, value, lambdaParams, value,
            CString(g, fgLamTypesText(g, types, NULL, NULL)));
        return fcFmt(g->c, "(%s.kind == K_Lambda && lamOf(%s)->nparams == %du)", value, value, lambdaParams);
    }
    if (fgIsArrayText(c->name)) {
        /* (a type argument that is an array type, "int[]", "Dog[][]" - DECISIONS Nachtrag 22.12.2026 (2): an array of that element type; one without an
         * element type becomes one when every element fits - vmHoldsArrayText of the VM) */
        int elem;
        const char* et;
        if (!ArrayOperandsOfTypeArg(g, fcStrN(g->c, c->name, fcArrTextElem(c->name)), &elem, &et)) return fcFmt(g->c, "(%s.kind == K_Array || %s.kind == K_Buffer)", value, value);
        if (elem == AE_U8 || elem == AE_Word) return fcFmt(g->c, "arrBufFits(%s, %s)", value, elem == AE_Word ? "true" : "false");
        return fcFmt(g->c, "(%s.kind == K_Array && arrOfFits(%s, %d, %s))", value, value, elem, TypeArrayUnitArgsOf(g, et, elem | (fcIsFrozenArrText(c->name) ? AE_FrozenFlag : 0)));
    }
    fcSetAdd(g->isOfTypes, c->name);
    enumerable = fgIsEnumView(g, c->name) ? fcFmt(g->c, "%s.kind == K_Array || %s.kind == K_Buffer || %s.kind == K_String || ", value, value, value) : "";
    return fcFmt(g->c, "(%s%s(%s))", enumerable, IsOfFn(g, c->name), value);
}

/* ArrayOfTypeArg (DeclaredType): the element of an array of this type argument and the text of a class; false: none */
static FcList* TArgNestedParts(FgGen* g, const char* text, const char** head);
static bool ArrayOfTypeArg(FgGen* g, const char* typeArg, int* elem, const char** text) {
    int code;
    const FcEnumType* et;
    if (typeArg) typeArg = fcTArgBare(g->c, typeArg);   /* (an array of `T` is a plain one, of a `defined int[]` one of `int[]`) */
    if (!typeArg || !*typeArg || typeArg[0] == '$' || streq0(typeArg, "any") || fcStartsWith(typeArg, "in:")) return false;
    if (fgIsArrayText(typeArg)) {   /* (an array of arrays: the entry `[<code>]<text>` of the arrays that are its elements) */
        int inner;
        const char* innerText;
        if (!ArrayOperandsOfTypeArg(g, fcStrN(g->c, typeArg, fcArrTextElem(typeArg)), &inner, &innerText)) return false;
        if (fcIsFrozenArrText(typeArg)) inner |= AE_FrozenFlag;
        *elem = AE_Class;
        *text = fcFmt(g->c, "[%d]%s", inner, innerText ? innerText : "");
        return true;
    }
    if (fgLambdaParamsOf(typeArg) >= 0) { *elem = AE_Class; *text = fcDtOfLambdaTArg(g->c, typeArg); return true; }
    {   /* (a number with a width: its arrays are of that width, a `List<byte>` keeps its bytes in an `int` array - vmArrOperandsOfTArg the same) */
        int bits = 0;
        bool flt = false, uns = false;
        if (fgNumberWidth(typeArg, &bits, &uns, &flt) && bits) {
            if (strchr(typeArg, ':')) return false;
            *elem = flt ? (bits == 8 ? AE_F8 : bits == 16 ? AE_F16 : bits == 32 ? AE_F32 : AE_F64) : uns ? AE_I64 : bits == 8 ? AE_I8 : bits == 16 ? AE_I16 : bits == 32 ? AE_I32 : g->program->intWidth < 64 ? AE_W64 : AE_I64;
            *text = NULL;
            return true;
        }
    }
    if (strchr(typeArg, '<')) {   /* (a generic class with its type arguments: the text of `List<int> ls[]`, ClassArrayCode) */
        const char* head = NULL;
        FcList* parts = TArgNestedParts(g, typeArg, &head);
        if (!parts) return false;
        *elem = AE_Class;
        *text = fcDtWithTypeArgs(g->c, fcDtOfName(g->c, head), parts);
        return true;
    }
    if ((code = fgTypedElementOf(typeArg)) != 0) { *elem = code & 0xFF; *text = NULL; return true; }
    if (fgNumberDemand(g->c, typeArg, NULL, NULL) || streq0(typeArg, "bool") || streq0(typeArg, "char") || streq0(typeArg, "word")) return false;
    if (ProgramEnumKnown(g, typeArg, &et)) { *elem = AE_Class; *text = fcFmt(g->c, "%s\x02%s", fcDtOfName(g->c, et->name), et->key); return true; }
    *elem = AE_Class;
    *text = fcDtOfName(g->c, typeArg);
    return true;
}

/* A nested type argument's text ("Dictionary<string,List<int>>") -> its head and its type arguments at the top level (NULL: not nested). */
static FcList* TArgNestedParts(FgGen* g, const char* text, const char** head) {
    const char* lt = strchr(text = fgPlainTArgText(text), '<');
    FcList* parts;
    int i, depth = 0;
    size_t start;
    if (!lt || text[0] == '$' || text[0] == '[' || fgIsArrayText(text)) return NULL;   /* ("List<int>[]" is an array type, not a nested one) */
    *head = fcStrN(g->c, text, (size_t)(lt - text));
    parts = fcListNew(g->c);
    for (start = (size_t)(lt - text) + 1, i = (int)start; text[i]; i++) {
        if (text[i] == '<') depth++;
        else if (text[i] == '>') { if (depth == 0) { fcListAdd(g->c, parts, (void*)fcStrN(g->c, text + start, (size_t)i - start)); break; } depth--; }
        else if (text[i] == ',' && depth == 0) { fcListAdd(g->c, parts, (void*)fcStrN(g->c, text + start, (size_t)i - start)); start = (size_t)i + 1; }
    }
    return parts;
}
/* The text a TArg is tested and typed by: the head of a nested one ("List<int>": List - its type arguments are checked by objFitsTArgs) */
static const char* TArgPlainText(FgGen* g, const char* text) { const char* head; return TArgNestedParts(g, text, &head) ? head : fcTArgBare(g->c, text); }

/* The TArg of a type argument text (`&ta_N`; NULL for "": not known). A nested one registers its type arguments and its head first (DECISIONS Nachtrag
 * 19.12.2026 (3)), and the targOf_ functions of its class for its objArg. */
static const char* TArgRef(FgGen* g, const char* text) {
    void* v;
    int id;
    if (!*text) return "NULL";
    if (fcDictTry(g->targIds, text, &v)) id = FC_VALI(v) - 1;
    else {
        int elem;
        const char* elemText;
        const char* head = NULL;
        FcList* parts = TArgNestedParts(g, text, &head);
        const char* plain = parts ? head : text;
        const char* of = fcTArgDefinedOf(g->c, text);
        if (of) { NoteDefinedTArgs(g); TArgRef(g, of); plain = parts ? head : of; }   /* (`defined int`: beside the TArg of `int`) */
        else if (parts) {
            int k;
            TArgRef(g, head);
            for (k = 0; k < parts->count; k++) { const char* p = (const char*)parts->items[k]; if (!streq0(p, "any")) TArgRef(g, p); TArgOfExpr(g, head, k, OwnerObj("o")); }
        }
        else if (fgIsArrayText(text)) TArgRef(g, fcStrN(g->c, text, fcArrTextElem(text)));   /* (its element type: an array type as an IEnumerable<T>, targFitsAt) */
        id = fcDictCount(g->targIds);
        fgNewEntry(g, FGT_TypeArguments, text);
        fcDictPut(g->targIds, fcStr(g->c, text), FC_IVAL(id + 1));
        HoldsExpr(g, "v", fgConditionOf(g->c, g->condCache, plain));
        if (ArrayOfTypeArg(g, text, &elem, &elemText) && elemText) ArrClassId(g, elemText);
    }
    return fcFmt(g->c, "&%sta_%d", Px, id);
}

/* Does the TArg of a number with a unit, of `byte` and `word` name that of its arrays (TArg.arr): the program makes a `T[]`, and the run time does not know their unit */
static bool ArrayCompanion(FgGen* g, const char* text) {
    return g->composesArrays && !fgIsArrayText(text) && text[0] != '!' && (streq0(text, "byte") || streq0(text, "word") || (strchr(text, ':') && !fcStartsWith(text, "in:") && fgNumberDemand(g->c, text, NULL, NULL)));
}

/* The object of the running method (none outside of a method). */
static FgOwner SelfObj(const FgFunc* f) { return fgHasSelf(f) ? OwnerSelf() : fgNoOwner; }

/* `T is of X` (OpCode.TypeParamIsOf): the names of the types that are X */
static const char* TypeIsOfTable(FgGen* g, const char* target) {
    void* v;
    int id;
    if (fcDictTry(g->typeIsOfIds, target, &v)) id = FC_VALI(v) - 1;
    else { id = fcDictCount(g->typeIsOfIds); fcDictPut(g->typeIsOfIds, fcStr(g->c, target), FC_IVAL(id + 1)); }
    return fcFmt(g->c, "%stio_%d", Px, id);
}
static FcList* TypeIsOfNames(FgGen* g, const char* target) {
    const char* wanted = fcPlainName(g->c, (const char*)fgSplit(g->c, target, '<')->items[0]);
    FcDict* names = fcDictNew(g->c, FC_KEY_STR);
    fcSetAdd(names, wanted);
    FC_DICT_EACH(g->program->program->classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        const FcRtClass* r;
        for (r = rc; r; r = r->base) {
            bool hit = streq0(fcPlainName(g->c, r->name), wanted);
            int i;
            for (i = 0; i < r->interfaces->count && !hit; i++) if (streq0(fcPlainName(g->c, (const char*)r->interfaces->items[i]), wanted)) hit = true;
            if (hit) { fcSetAdd(names, fcPlainName(g->c, rc->name)); break; }
        }
    }
    return fgSortedKeys(g->c, names, true);
}

/* The C++ expression (TArgs) of the type arguments of a SetTypeArgs text */
static const char* TArgsExpr(FgGen* g, FgFunc* f, const char* text) {
    FcList* parts = fgSplit(g->c, text, '|');
    FcBuf b = {0};
    int i;
    if (!strchr(text, '$')) {
        void* v;
        int id;
        if (fcDictTry(g->targListIds, text, &v)) id = FC_VALI(v) - 1;
        else {
            for (i = 0; i < parts->count; i++) TArgRef(g, (const char*)parts->items[i]);
            id = fcDictCount(g->targListIds);
            fcDictPut(g->targListIds, fcStr(g->c, text), FC_IVAL(id + 1));
        }
        return fcFmt(g->c, "%stl_%d", Px, id);
    }
    fcBufFmt(&b, "internTArgsV(%d", parts->count);
    for (i = 0; i < parts->count; i++) {
        const char* t = (const char*)parts->items[i];
        const char* part;
        fcBufStr(&b, ", ");
        if (t[0] == '?' || (t[0] != '$' && strchr(t, '$'))) {   /* (nested, `List<$0@Box>`: made at run time - DECISIONS Nachtrag 19.12.2026 (3)) */
            FgDollarAround around;
            around.open = false; around.callTArgs = f->hasCallTArgs ? "ctargs" : NULL;
            around.owner = SelfObj(f);
            part = TArgText(TokenCExpr(g, t, DollarAround, &around));
        }
        else if (t[0] != '$') part = TArgRef(g, t);
        else if (t[1] == '=') part = TArgOfArguments(g, t);
        else {
            int at = fgIndexOf(t, '@');
            int k = atoi(t + 1);
            if (at == (int)strlen(t) - 1) part = f->hasCallTArgs ? fcFmt(g->c, "(ctargs ? ctargs[%d] : NULL)", k) : "NULL";
            else part = fgHasSelf(f) ? TArgOfExpr(g, t + at + 1, k, SelfObj(f)) : "NULL";
        }
        fcBufStr(&b, part);
    }
    fcBufChar(&b, ')');
    return fcBufDone(g->c, &b);
}

/* A local array with its elements, C89 style (`T a[n]; a[0] = x; ...`). */
static const char* CArray(FgGen* g, const char* type, const char* name, FcList* items) {
    FcBuf b = {0};
    int i;
    fcBufFmt(&b, "%s %s[%d]; ", type, name, items->count > 1 ? items->count : 1);
    for (i = 0; i < items->count; i++) fcBufFmt(&b, "%s[%d] = %s; ", name, i, (const char*)items->items[i]);
    return fcBufDone(g->c, &b);
}

static const char* NewObjectCall(FgGen* g, const FgClassInfo* cls, const char* owner);
static const char* DefaultArgsPre(FgGen* g, FcProto* proto, int argc, const char* self, const char* list, const char** args);
static const char* FrzInitEnter(const FgClassInfo* cls);
static const char* FrzInitLeave(const FgClassInfo* cls);
/* taf_N: the first value of a `defined` type argument of this type (TArg.first; vmFirstPlain and OP_FirstValue of the VM); "NULL": there is none, or the
 * program never asks (OpCode.FirstValue) */
static const char* TArgFirstFn(FgGen* g, const char* text, int id, FcBuf* sb) {
    const char* value = NULL;
    const char* nk;
    const char* nd;
    const FcEnumType* et = NULL;
    if (!g->usesFirstValue || !*text || streq0(text, "any") || fgIsArrayText(text) || fgLambdaParamsOf(text) >= 0) return "NULL";
    if (fgNumberDemand(g->c, text, &nk, &nd)) {
        const char* demand = fgTrimStart(nd, '#');
        const char* unit = streq0(demand, "any") || fcStartsWith(demand, "any ") ? "0" : UnitC(g, UnitId(g, DemandUnit(g, demand)));
        int bits = 0;
        fgNumberWidth(text, &bits, NULL, NULL);
        value = bits == 64 && g->program->intWidth < 64 && streq0(nk, "int") ? fcFmt(g->c, "IntW(0, %s, 64)", unit) : fcFmt(g->c, "%s(0, %s)", streq0(nk, "int") ? "Int" : "Float", unit);
    }
    else if (streq0(text, "bool")) value = "Bool(false)";
    else if (streq0(text, "char")) value = "Char(0)";
    else if (streq0(text, "word")) value = "WordV(0)";
    else if (streq0(text, "string")) value = Constant(g, fcMakeString(g->c, ""));
    else if (!strchr(text, '<') && ProgramEnumKnown(g, text, &et) && et->names->count > 0) value = Constant(g, fcMakeEnum(g->c, *(int64_t*)et->values->items[0], et));
    if (!value) return "NULL";   /* (an object has none: fireNoFirstValue) */
    fcBufFmt(sb, "static Value %staf_%d(const TArg* self, OwnList* list) { (void)self; (void)list; return %s; }\n", Px, id, value);
    return fcFmt(g->c, "%staf_%d", Px, id);
}

/* The type arguments' tables: a TArg per text, the constant lists and the `targOf_` functions. */
static int fgCmpTargOf(const void* a, const void* b) { return fgCmpNameArgc(a, b); }
static int fgCmpIdValue(const void* a, const void* b) {
    const FcDictEntry* x = *(const FcDictEntry* const*)a;
    const FcDictEntry* y = *(const FcDictEntry* const*)b;
    int vx = FC_VALI(x->value), vy = FC_VALI(y->value);
    return vx < vy ? -1 : vx > vy;
}
/* the entries of a dictionary text -> id + 1, ordered by the id (OrderBy(kv => kv.Value)) */
static FcList* fgByValue(FgGen* g, const FcDict* d) {
    FcList* l = fcListNew(g->c);
    FC_DICT_EACH(d, e) fcListAdd(g->c, l, e);
    if (l->count > 1) qsort(l->items, (size_t)l->count, sizeof(void*), fgCmpIdValue);
    return l;
}
/* The display of a type argument's text, nested: "Dictionary<string, List<int>>" (vmTTextDisplayAt of the VM, fireTArgCompose: the same) */
static const char* fgDisplayNested(FgGen* g, const char* text) {
    const char* head;
    FcList* parts = TArgNestedParts(g, text, &head);
    FcBuf b = {0};
    int k;
    const char* definedOf = fcTArgDefinedOf(g->c, text);
    if (fgIsArrayText(text) && fcIsFrozenArrText(text)) {   /* (`frozen defined int[]`; the arrays in it are frozen too, the text says it once) */
        const char* in = fgDisplayNested(g, fcStrN(g->c, text, fcArrTextElem(text)));
        return fcStartsWith(in, "frozen ") ? fcFmt(g->c, "%s[]", in) : fcFmt(g->c, "frozen %s%s[]", definedOf ? "defined " : "", in);
    }
    if (definedOf) return fcFmt(g->c, "defined %s", fgDisplayNested(g, definedOf));
    if (fgIsArrayText(text) && strchr(text, '~')) {
        const char* in = fgDisplayNested(g, fcStrN(g->c, text, strlen(text) - 2));
        return fcFmt(g->c, fcStartsWith(in, "frozen ") ? "(%s)[]" : "%s[]", in);
    }
    if (fgIsArrayText(text) && (strchr(text, '<') || fcStartsWith(text, "lambda/"))) return fcFmt(g->c, "%s[]", fgDisplayNested(g, fcStrN(g->c, text, fcArrTextElem(text))));
    if (fgLambdaParamsOf(text) >= 0) {   /* (a lambda type: as a program writes it, where the text carries its types - lamTypesDisplay of the run time) */
        const char* types = fcLambdaTArgTypes(g->c, text);
        if (types && strchr(types, '\x08')) fgLamUnit(g, strchr(strchr(types, '\x08'), '\x07'));
        return types ? fcLambdaTypesDisplay(g->c, types, fgLambdaParamsOf(text)) : fcFmt(g->c, "lambda with %d parameter(s)", fgLambdaParamsOf(text));
    }
    if (!parts) return streq0(text, "any") ? "any" : fgDisplayOf(g->c, text);
    fcBufFmt(&b, "%s<", fgDisplayOf(g->c, head));
    for (k = 0; k < parts->count; k++) fcBufFmt(&b, "%s%s", k ? ", " : "", fgDisplayNested(g, (const char*)parts->items[k]));
    fcBufChar(&b, '>');
    return fcBufDone(g->c, &b);
}
/* ---- the interfaces of the program as the run time follows them (TYPING 2/3): the table of compiler.c InterfaceRelationText - the variance of each type
 * parameter, the interfaces it extends with their type arguments ---- */
static const char* fgIfaceRel(FgGen* g, const char* name) {
    FcList* v = g->program && g->program->program ? g->program->program->variances : NULL;
    const char* plain;
    int i;
    if (!v || !name) return NULL;
    plain = fcPlainName(g->c, name);
    for (i = 0; i + 1 < v->count; i += 2)
        if (streq0((const char*)v->items[i], name) || streq0(fcPlainName(g->c, (const char*)v->items[i]), plain)) return (const char*)v->items[i + 1];
    return NULL;
}
/* "+=" for `IDictionary<out K, V>`: one character per type parameter; NULL: none declared */
static const char* fgVarianceText(FgGen* g, const char* name) {
    const char* t = fgIfaceRel(g, name);
    const char* end;
    const char* q;
    if (!t) return NULL;
    end = strchr(t, '\x05');
    if (!end) end = t + strlen(t);
    for (q = t; q < end; q++) if (*q != '=') return fcStrN(g->c, t, (size_t)(end - t));
    return NULL;
}
/* the interfaces `name` extends, with the type arguments it gives them ("IEnumerable<$0>") */
static FcList* fgIfaceBases(FgGen* g, const char* name) {
    const char* t = fgIfaceRel(g, name);
    const char* b = t ? strchr(t, '\x05') : NULL;
    return b ? fgSplit(g->c, b + 1, '\x06') : fcListNew(g->c);
}
/* The token of the k-th type argument that the interface `iface` (its type arguments `args`; NULL: its own, "$j") gives the interface `target` it is or
 * extends - over other interfaces, the first way counts; NULL: `target` is not reached. */
static const char* IfaceViewToken(FgGen* g, const char* iface, FcList* args, const char* target, int k, int depth) {
    FcList* bases;
    int i;
    if (streq0(iface, target) || streq0(fcPlainName(g->c, iface), fcPlainName(g->c, target)))
        return !args ? fcFmt(g->c, "$%d", k) : k < args->count ? (const char*)args->items[k] : "";
    if (depth > 16) return NULL;
    bases = fgIfaceBases(g, iface);
    for (i = 0; i < bases->count; i++) {
        const char* b = (const char*)bases->items[i];
        const char* text = args ? fcTypeTextSubst(g->c, b, args) : b;
        const char* head = NULL;
        FcList* parts = TArgNestedParts(g, text, &head);
        const char* got = IfaceViewToken(g, parts ? head : text, parts ? parts : fcListNew(g->c), target, k, depth + 1);
        if (got) return got;
    }
    return NULL;
}
/* the interfaces `iface` is: itself and those it extends (plain names) */
static void fgIfaceClosure(FgGen* g, const char* iface, FcDict* names, int depth) {
    FcList* bases;
    int i;
    if (!fcSetAdd(names, fcPlainName(g->c, iface)) || depth > 16) return;
    bases = fgIfaceBases(g, iface);
    for (i = 0; i < bases->count; i++) {
        const char* head = NULL;
        const char* b = (const char*)bases->items[i];
        fgIfaceClosure(g, TArgNestedParts(g, b, &head) ? head : b, names, depth + 1);
    }
}
/* tav_<Class>: the type arguments of a TArg of the class `head` as the class itself, a base class or an interface of its chain (TArg.asArg) */
static const char* TArgAsArgFn(FgGen* g, const char* head) {
    FcBuf sb = {0};
    const FcRtClass* rc = fgClassOf(g, head);
    const FcRtClass* c;
    FcDict* seen = fcDictNew(g->c, FC_KEY_STR);
    int i, j;
    fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static const TArg* %stav_%s(const TArg* t, const char* cls, int k) {\n    (void)t; (void)k;\n", Px, Mangle(g, head));
    if (!rc) {   /* (an interface: itself and the interfaces it extends, with the type arguments it gives them - TYPING 2) */
        FcDict* names = fcDictNew(g->c, FC_KEY_STR);
        FcList* sorted;
        fgIfaceClosure(g, head, names, 0);
        sorted = fgSortedKeys(g->c, names, true);
        for (i = 0; i < sorted->count; i++) {
            const char* n = (const char*)sorted->items[i];
            fcBufFmt(&sb, "    if (strcmp(cls, %s) == 0) switch (k) { ", CString(g, n));
            for (j = 0; j < 16; j++) {
                const char* tok = IfaceViewToken(g, head, NULL, n, j, 0);
                if (!tok || !*tok) break;
                fcBufFmt(&sb, "case %d: return %s; ", j, TArgText(TokenCExpr(g, tok, DollarOfTArg, (void*)"t")));
            }
            fcBufStr(&sb, "default: return NULL; }\n");
        }
        fcBufStr(&sb, "    return NULL;\n}\n");
        return fcBufDone(g->c, &sb);
    }
    for (c = rc; c; c = c->base) {
        FcList* names = fcListNew(g->c);
        FcList* counts = fcListNew(g->c);
        fcListAdd(g->c, names, (void*)c->name);
        fcListAdd(g->c, counts, FC_IVAL(c->decl && c->decl->typeParams ? c->decl->typeParams->count : 0));
        for (i = 0; i < c->interfaces->count; i++) {
            FcList* texts = c->interfaceTypeArgs && i < c->interfaceTypeArgs->count ? (FcList*)c->interfaceTypeArgs->items[i] : NULL;
            fcListAdd(g->c, names, c->interfaces->items[i]);
            fcListAdd(g->c, counts, FC_IVAL(texts ? texts->count : 0));
        }
        for (i = 0; i < names->count; i++) {
            const char* n = (const char*)names->items[i];
            int count = FC_VALI(counts->items[i]);
            if (!fcSetAdd(seen, n)) continue;
            fcBufFmt(&sb, "    if (strcmp(cls, %s) == 0) ", CString(g, n));
            if (count == 0) { fcBufStr(&sb, "return NULL;\n"); continue; }
            fcBufStr(&sb, "switch (k) { ");
            for (j = 0; j < count; j++) {
                const char* tok = ViewToken(g, rc, n, j);
                fcBufFmt(&sb, "case %d: return %s; ", j, tok ? TArgText(TokenCExpr(g, tok, DollarOfTArg, (void*)"t")) : "NULL");
            }
            fcBufStr(&sb, "default: return NULL; }\n");
        }
    }
    fcBufStr(&sb, "    return NULL;\n}\n");
    return fcBufDone(g->c, &sb);
}
/* The element type of an array or a buffer as a type argument - the `T` of `class extends T[]` (docs/spec/ARRAY_EXTENSIONS.md 4): by the value, since an
 * array is no object. A typed array of numbers gives `int`/`float`/`bool`/`char`, one of a class (a string, an enum, an interface) that type, a buffer
 * `int` (bytes) or `word`; NULL where the array carries none (`any a[]`, arrays of arrays): not known, as in the VM (vmTypeArgOfAt). */
/* an array of a generic class whose entry carries type arguments, `List<int> ls[]`: the type argument an element is, "List<int>" (NULL: none) */
static const char* ArrClassTArgText(FgGen* g, const char* text) {
    FgSpec* spec = fgArrKeyIsArray(text) ? NULL : FG_SPEC(fgAeClassText(g->c, text));
    const char* single = spec ? fgSpecSingleName(spec) : NULL;
    FcBuf b = {0};
    int a;
    if (!single || !*single || !spec->typeArgs || spec->typeArgs->count == 0) return NULL;
    fcBufStr(&b, single);
    fcBufChar(&b, '<');
    for (a = 0; a < spec->typeArgs->count; a++) { const char* ta = (const char*)spec->typeArgs->items[a]; if (a) fcBufChar(&b, ','); fcBufStr(&b, ta && *ta ? ta : "any"); }
    fcBufChar(&b, '>');
    return fcBufDone(g->c, &b);
}
/* the type argument an element of the arrays of an entry of g_arrClasses is, as the compiler writes it (TypeArgText; the VM: g_vmArrTArg): the class
 * ("Dog", "List<int>", "lambda/1"), of an array of arrays the type argument of its element arrays and "[]"; NULL: not known (a unit) */
/* a number of an element type as a type argument: with its width (`T` of an `int[16] a[]` is `int[16]`, of a buffer `byte`); NULL: no number */
static const char* ArrNumberTArg(int code) {
    static const char* const names[] = { NULL, "int[8]", "int[16]", "int[32]", "int", "float[8]", "float[16]", "float[32]", "float" };
    return code == AE_U8 ? "byte" : code == AE_W64 ? "int[64]" : code >= AE_I8 && code <= AE_F64 ? names[code] : NULL;
}
static const char* ArrKeyTArgText(FgGen* g, const char* text) {
    if (fgArrKeyIsArray(text)) {
        int code = fgArrKeyCode(text) & 0x3F;
        const char* rest = fgArrKeyRest(text);
        const char* in = code == AE_U8 ? "byte" : code == AE_Word ? "word" : code == AE_Class ? (rest ? ArrKeyTArgText(g, rest) : NULL)
            : code == AE_Bool ? "bool" : code == AE_Char ? "char" : ArrNumberTArg(code);
        if (in && rest && ((code >= AE_I8 && code <= AE_F64) || code == AE_W64)) in = fcFmt(g->c, "%s:%s", in, fgTrimStart(rest, '#'));   /* ("float:m[]") */
        return in ? fcFmt(g->c, fgArrKeyCode(text) & 0x80 ? "%s~[]" : "%s[]", in) : NULL;
    }
    if (ArrClassTArgText(g, text)) return ArrClassTArgText(g, text);
    return fgSpecSingleName(FG_SPEC(fgAeClassText(g->c, text)));
}
static const char* ArrayTArgOf(FgGen* g, int k) {
    FcBuf sb = {0};
    FcList* names = fgSortedKeys(g->c, g->arrClasses, true);
    FcList* refs = fcListNew(g->c);
    FcList* ids = fcListNew(g->c);
    const char* fn = TArgOfFn(g, "$array", k);
    const char* refByte = TArgRef(g, "byte");
    const char* refBool = TArgRef(g, "bool");
    const char* refChar = TArgRef(g, "char");
    const char* refWord = TArgRef(g, "word");
    int i;
    /* (the type arguments first: one of them can add an array class) */
    for (i = 0; i < names->count; i++) {
        const char* text = (const char*)names->items[i];
        const char* single = ArrKeyTArgText(g, text);   /* (the key is a DeclaredType text or the key of an array of arrays; the type argument as the compiler writes it) */
        void* v;
        if (!single || !*single || !fcDictTry(g->arrClasses, text, &v)) continue;
        fcListAdd(g->c, refs, (void*)TArgRef(g, single));
        fcListAdd(g->c, ids, v);
    }
    fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static const TArg* %s(Value v) {\n", fn);
    fcBufStr(&sb, "    const ArrTyped* t_;\n");
    if (k != 0) { fcBufStr(&sb, "    (void)v; (void)t_;\n    return NULL;\n}\n"); return fcBufDone(g->c, &sb); }
    fcBufFmt(&sb, "    if (v.kind == K_Buffer) return bufIsBytes(bufOf(v)) ? %s : %s;\n", refByte, refWord);
    fcBufStr(&sb, "    if (v.kind != K_Array || (t_ = arrOf(v)->typed) == NULL) return NULL;\n");
    fcBufStr(&sb, "    if (t_->flags & TU_CLASS) {\n");
    for (i = 0; i < refs->count; i++) fcBufFmt(&sb, "        if (t_->unit == (uint32_t)%s) return %s;\n", ArrClassC(g, FC_VALI(ids->items[i])), (const char*)refs->items[i]);
    fcBufStr(&sb, "        return arrClassTArg(t_->unit);\n    }\n");   /* (arrays of an array type made at run time: `[[u!int]].ToList()`) */
    fcBufStr(&sb, "    if (t_->flags & (TU_UNIT | TU_DIMONLY | TU_ANY)) {\n");
    {
        FcList* units = fgSortedKeys(g->c, g->arrUnitTArgs, true);
        for (i = 0; i < units->count; i++) fcBufFmt(&sb, "        if (%s) return %s;\n", (const char*)fcDictGet(g->arrUnitTArgs, units->items[i]), TArgRef(g, (const char*)units->items[i]));
    }
    /* (a library module does not see which arrays the program makes: one of any unit of every number) */
    if (LibraryRole) for (i = AE_I8; i <= AE_F64; i++) {
        const char* any = fcFmt(g->c, "%s:any", ArrNumberTArg(i));
        if (!fcDictHas(g->arrUnitTArgs, any)) fcBufFmt(&sb, "        if (t_->elem == %d && (t_->flags & TU_ANY)) return %s;\n", i, TArgRef(g, any));
    }
    /* (a unit the program does not name in a type argument: `[u!int].ToList()`) */
    if (g->program->intWidth < 64) fcBufFmt(&sb, "        if (t_->elem == E_W64 && !(t_->flags & (TU_DIMONLY | TU_ANY))) return fireTArgUnit(%s, t_->unit);\n", TArgRef(g, "int[64]"));
    fcBufFmt(&sb, "        if (!(t_->flags & (TU_DIMONLY | TU_ANY))) return t_->elem == E_I64 ? fireTArgUnit(%s, t_->unit) : t_->elem == E_F64 ? fireTArgUnit(%s, t_->unit) : NULL;\n", TArgRef(g, "int"), TArgRef(g, "float"));
    fcBufStr(&sb, "        return NULL;\n    }\n");
    fcBufStr(&sb, "    switch (t_->elem) {\n");
    for (i = AE_I8; i <= AE_F64; i++) fcBufFmt(&sb, "        case %d: return %s;\n", i, TArgRef(g, ArrNumberTArg(i)));
    if (g->program->intWidth < 64) fcBufFmt(&sb, "        case E_W64: return %s;\n", TArgRef(g, "int[64]"));
    fcBufFmt(&sb, "        case E_U8: return %s;\n", refByte);
    fcBufFmt(&sb, "        case E_Bool: return %s;\n        case E_Char: return %s;\n", refBool, refChar);
    fcBufStr(&sb, "        default: return NULL;\n    }\n}\n");
    return fcBufDone(g->c, &sb);
}
static const char* TArgTables(FgGen* g, bool withTargOf) {
    FcBuf targOfCode = {0};
    FcBuf viewCode = {0};
    FcBuf sb = {0};
    FcDict* targOfDone = fcDictNew(g->c, FC_KEY_STR);
    FcDict* asArgDone = fcDictNew(g->c, FC_KEY_STR);
    FcDict* objArgArity = fcDictNew(g->c, FC_KEY_STR);
    FcDict* bodies = fcDictNew(g->c, FC_KEY_STR);
    FcList* byId;
    FcDict* stepDone = fcDictNew(g->c, FC_KEY_STR);
    FcBuf stepCode = {0};
    bool changed = true;
    int i;
    fcBufStr(&stepCode, "");
    fcBufStr(&targOfCode, "");
    fcBufStr(&viewCode, "");
    fcBufStr(&sb, "");
    /* (until nothing new: the functions of a round can name type arguments and targOf_ functions that were not there - DECISIONS Nachtrag 19.12.2026 (3)) */
    while (changed) {
        FcList* targOfs = fcListNew(g->c);
        changed = false;
        /* (the table of the arrays names the type arguments of their elements: ArrClassTable, written later) */
        if (Modular && (!LibraryRole || g->plugin)) {
            FcList* names = fgSortedKeys(g->c, g->arrClasses, true);
            for (i = 0; i < names->count; i++) {
                const char* elem = ArrKeyTArgText(g, (const char*)names->items[i]);
                if (elem && *elem) TArgRef(g, elem);
            }
        }
        if (withTargOf) { FC_DICT_EACH(g->targOfs, e) if (!fcDictHas(targOfDone, e->key)) { fcListAdd(g->c, targOfs, e->value); fcSetAdd(targOfDone, e->key); } }
        if (targOfs->count > 1) qsort(targOfs->items, (size_t)targOfs->count, sizeof(void*), fgCmpTargOf);
        if (targOfs->count) changed = true;
        for (i = 0; i < targOfs->count; i++) {
            FgNameArgc* t = (FgNameArgc*)targOfs->items[i];
            const char* cls = t->name;
            int k = t->argc, ci;
            FcList* caseIds = fcListNew(g->c);
            FcList* caseExprs = fcListNew(g->c);
            FcList* groups = fcListNew(g->c);
            if (streq0(cls, "$array")) { fcBufStr(&targOfCode, ArrayTArgOf(g, k)); continue; }
            if (Modular) { fcBufStr(&targOfCode, ModTArgOf(g, cls, k)); continue; }
            for (ci = 0; ci < g->classList->count; ci++) {
                FgClassInfo* info = (FgClassInfo*)g->classList->items[ci];
                const char* token = ViewToken(g, info->rc, cls, k);
                const char* expr;
                if (!token) continue;
                expr = TArgText(TokenCExpr(g, token, DollarOfObj, (void*)"o"));
                fcListAdd(g->c, caseIds, FC_IVAL(info->id));
                fcListAdd(g->c, caseExprs, (void*)expr);
                if (!fcListHasStr(groups, expr)) fcListAdd(g->c, groups, (void*)expr);
            }
            fcBufFmt(&targOfCode, "FIRE_MAYBE_UNUSED %sinline const TArg* targOf_%s_%d(Obj* o) {\n", HelperStorage, Mangle(g, cls), k);
            fcBufStr(&targOfCode, "    if (!o) return NULL;\n");
            fcBufStr(&targOfCode, "    switch (o->cls) {\n");
            for (ci = 0; ci < groups->count; ci++) {
                int m;
                fcBufStr(&targOfCode, "        ");
                for (m = 0; m < caseIds->count; m++) if (streq0((const char*)caseExprs->items[m], (const char*)groups->items[ci])) fcBufFmt(&targOfCode, "case %d: ", FC_VALI(caseIds->items[m]));
                fcBufFmt(&targOfCode, "return %s;\n", (const char*)groups->items[ci]);
            }
            fcBufStr(&targOfCode, "        default: return NULL;\n");
            fcBufStr(&targOfCode, "    }\n");
            fcBufStr(&targOfCode, "}\n");
        }
        if (g->composesArrays) {   /* (the array types of the numbers the run time cannot make one of, ArrayCompanion) */
            FcList* numbers = fcListNew(g->c);
            FC_DICT_EACH(g->targIds, e) if (ArrayCompanion(g, (const char*)e->key) && !fcDictHas(g->targIds, fcFmt(g->c, "%s[]", (const char*)e->key))) fcListAdd(g->c, numbers, (void*)e->key);
            for (i = 0; i < numbers->count; i++) { TArgRef(g, fcFmt(g->c, "%s[]", (const char*)numbers->items[i])); changed = true; }
        }
        if (g->targSteps) {   /* (the element type of every array type that is a type argument: the step `[` of a condition's place, fireWhereStep) */
            FcList* arrays = fcListNew(g->c);
            FC_DICT_EACH(g->targIds, e) {
                const char* text = (const char*)e->key;
                size_t n = strlen(text);
                if (!fcDictHas(stepDone, text) && ((fcEndsWith(text, "[]") && n > 2 && text[n - 3] != '!') || streq0(text, "string"))) fcListAdd(g->c, arrays, (void*)text);
            }
            for (i = 0; i < arrays->count; i++) {
                const char* text = (const char*)arrays->items[i];
                const char* self = TArgRef(g, text);
                const char* elem = streq0(text, "string") ? "char" : fcStrN(g->c, text, fcArrTextElem(text));
                fcSetAdd(stepDone, text);
                changed = true;
                if (streq0(elem, "any")) continue;
                fcBufFmt(&stepCode, "    if (t == %s || !strcmp(t->display, (%s)->display)) return %s;\n", self, self, TArgRef(g, elem));
            }
        }
        {   /* (the asArg of every class a TArg names; the arity of the objArg of every head of a nested one) */
            FcDict* headSet = fcDictNew(g->c, FC_KEY_STR);
            FcList* heads;
            FC_DICT_EACH(g->targIds, e) {
                const char* text = (const char*)e->key;
                const char* nh = NULL;
                FcList* parts = TArgNestedParts(g, text, &nh);
                const char* head = TArgHeadOf(g, text);
                if (parts && nh) {
                    void* was;
                    if (!fcDictTry(objArgArity, nh, &was) || FC_VALI(was) < parts->count) fcDictPut(objArgArity, nh, FC_IVAL(parts->count));
                }
                if (head && (fgClassOf(g, head) || fgIfaceBases(g, head)->count > 0) && !fcDictHas(asArgDone, head)) fcSetAdd(headSet, head);
            }
            heads = fgSortedKeys(g->c, headSet, true);
            for (i = 0; i < heads->count; i++) {
                fcSetAdd(asArgDone, (const char*)heads->items[i]);
                fcBufStr(&viewCode, TArgAsArgFn(g, (const char*)heads->items[i]));
                changed = true;
            }
        }
    }
    if (g->targSteps) {
        fcBufFmt(&viewCode, "FIRE_MAYBE_UNUSED static const void* %stargStep(const void* h, const char* cls, int k) {\n    const TArg* t = targPlain((const TArg*)h);\n    if (cls) return fireWhereTArgView(t, cls, k);\n%s    return t && !t->holds && t->args ? t->args[0] : NULL;\n}\n", Px, fcBufDone(g->c, &stepCode));
    }
    {   /* tao_<Head>: an object's type arguments as that class or interface (TArg.objArg), through its targOf_ functions */
        FcList* heads = fgSortedKeys(g->c, objArgArity, true);
        for (i = 0; i < heads->count; i++) {
            const char* head = (const char*)heads->items[i];
            int n = FC_VALI(fcDictGet(objArgArity, head)), k;
            fcBufFmt(&viewCode, "FIRE_MAYBE_UNUSED static const TArg* %stao_%s(Obj* o, int k) { switch (k) { ", Px, Mangle(g, head));
            for (k = 0; k < n; k++) fcBufFmt(&viewCode, "case %d: return %s(o); ", k, TArgOfFn(g, head, k));
            fcBufStr(&viewCode, "default: return NULL; } }\n");
        }
    }
    {   /* (the declarations of the view functions before the TArgs that point at them) */
        FC_DICT_EACH(asArgDone, e) fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static const TArg* %stav_%s(const TArg* t, const char* cls, int k);\n", Px, Mangle(g, (const char*)e->key));
        FC_DICT_EACH(objArgArity, e) fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static const TArg* %stao_%s(Obj* o, int k);\n", Px, Mangle(g, (const char*)e->key));
    }
    fgTableWritten(g, FGT_TypeArguments);
    byId = fgByValue(g, g->targIds);
    {   /* (a nested TArg after those it names: by depth) */
        FcList* ordered = fcListNew(g->c);
        int depth, maxDepth = 0;
        for (i = 0; i < byId->count; i++) { const char* t = (const char*)((FcDictEntry*)byId->items[i])->key; int d = 0; const char* q; for (q = t; *q; q++) if (*q == '<') d++; if (d > maxDepth) maxDepth = d; }
        for (depth = 0; depth <= maxDepth; depth++)
            for (i = 0; i < byId->count; i++) { const char* t = (const char*)((FcDictEntry*)byId->items[i])->key; int d = 0; const char* q; for (q = t; *q; q++) if (*q == '<') d++; if (d == depth) fcListAdd(g->c, ordered, byId->items[i]); }
        byId = ordered;
    }
    for (i = 0; i < byId->count; i++) {
        FcDictEntry* e = (FcDictEntry*)byId->items[i];
        const char* text = (const char*)e->key;
        const char* nestedHead = NULL;
        FcList* parts = TArgNestedParts(g, text, &nestedHead);
        const char* definedOf = fcTArgDefinedOf(g->c, text);
        const char* plain = parts ? nestedHead : definedOf ? definedOf : text;
        const char* head = TArgHeadOf(g, text);
        int id = FC_VALI(e->value) - 1, arrElem = 0, arrClass = 0, elemOfArg;
        const FgCond* condition = fgConditionOf(g->c, g->condCache, plain);
        const char* holds = HoldsExpr(g, "v", condition);
        const char* kind = "0";
        const char* adapt = "NULL";
        const char* nk;
        const char* nd;
        const char* elemText;
        const char* isA;
        const char* nestedFields;
        if (definedOf) {   /* (`defined int`: the TArg of `int` - of a smaller number, so written already - with another display; `defined int[]`: `elems`) */
            const char* rest = (const char*)fcDictGet(bodies, definedOf);
            const char* first = TArgFirstFn(g, definedOf, id, &sb);
            fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static const TArg %sta_%d = {%s, %s, %s, %s%s};\n", Px, id, CString(g, fgDisplayNested(g, text)), rest, TArgRef(g, definedOf), first, text[0] == '!' ? "" : ", true");
            continue;
        }
        if (fgNumberDemand(g->c, text, &nk, &nd)) {
            const char* demand = fgTrimStart(nd, '#');
            kind = streq0(nk, "int") ? "K_Int" : "K_Float";
            if (fcStartsWith(demand, "any ")) holds = fcFmt(g->c, "%s && unitCompatible(unitOf(v), %s)", holds, UnitC(g, UnitId(g, DemandUnit(g, demand + 4))));
            else if (!streq0(demand, "any")) holds = fcFmt(g->c, "%s && v.unit == %s", holds, UnitC(g, UnitId(g, DemandUnit(g, demand))));
            {   /* (the width, feature level 7: a value of the kind that does not fit is the ArgumentException of the checked conversion, a float is rounded) */
                int bits = 0;
                bool uns = false, flt = false;
                fgNumberWidth(text, &bits, &uns, &flt);
                if (bits) holds = flt ? fcFmt(g->c, "%s && fire_floatFitsWidth((double)v.f, %d)", holds, bits) : fcFmt(g->c, "%s && fire_intFitsWidth(v.i, %d, %s)", holds, bits, uns ? "true" : "false");
                /* (a `byte` is raw data without a unit: a number with one is not converted into "no unit" - the width takes the unit away, as in the VM) */
                if (bits && (streq0(fgTrimStart(nd, '#'), "any") || (uns && !strchr(text, ':')))) {
                    fcBufFmt(&sb, "static Value %staa_%d(Value v) { return convertWidthChecked(v, %d, %s, %s); }\n", Px, id, bits, flt ? "true" : "false", uns ? "true" : "false");
                    adapt = fcFmt(g->c, "%staa_%d", Px, id);
                } else if (bits) {
                    fcBufFmt(&sb, "static Value %staa_%d(Value v) { v = %s; return g_unwind.active ? v : convertWidthChecked(v, %d, %s, %s); }\n", Px, id, AdaptUnitCall(g, "v", nd), bits, flt ? "true" : "false", uns ? "true" : "false");
                    adapt = fcFmt(g->c, "%staa_%d", Px, id);
                } else if (!streq0(nd, "any")) {
                    fcBufFmt(&sb, "static Value %staa_%d(Value v) { return %s; }\n", Px, id, AdaptUnitCall(g, "v", nd));
                    adapt = fcFmt(g->c, "%staa_%d", Px, id);
                }
            }
        }
        fcBufFmt(&sb, "static bool %stah_%d(Value v) { return %s; }\n", Px, id, holds);
        if (ArrayOfTypeArg(g, text, &elemOfArg, &elemText)) { arrElem = elemOfArg + 1; arrClass = elemText ? ArrClassId(g, elemText) : 0; }
        isA = IsANames(g, plain, fcFmt(g->c, "%stai_%d", Px, id), &sb);
        if (parts) {
            FcList* refs = fcListNew(g->c);
            int k;
            for (k = 0; k < parts->count; k++) fcListAdd(g->c, refs, (void*)TArgRef(g, streq0((const char*)parts->items[k], "any") ? "" : (const char*)parts->items[k]));
            fcBufFmt(&sb, "static const TArg* const %sta_%d_a[] = {%s};\n", Px, id, fgJoin(g->c, refs, ", "));
        }
        else if (fgIsArrayText(text)) fcBufFmt(&sb, "static const TArg* const %sta_%d_a[] = {%s};\n", Px, id, TArgRef(g, fcStrN(g->c, text, fcArrTextElem(text))));
        nestedFields = fcFmt(g->c, ", %s, %s, %d, %s, %s, %s", head ? CString(g, head) : "NULL", parts || fgIsArrayText(text) ? fcFmt(g->c, "%sta_%d_a", Px, id) : "NULL", parts ? parts->count : 0,
            parts && head && fcDictHas(objArgArity, head) ? fcFmt(g->c, "%stao_%s", Px, Mangle(g, head)) : "NULL",
            head && fcDictHas(asArgDone, head) ? fcFmt(g->c, "%stav_%s", Px, Mangle(g, head)) : "NULL",
            head && fgVarianceText(g, head) ? CString(g, fgVarianceText(g, head)) : "NULL");
        /* (a type argument the stripped program no longer names is still written: unused, not an error under -Werror=all - the ESP SDKs) */
        {
            const char* body = fcFmt(g->c, "%stah_%d, %s, %s, %s, %d, %d, %s%s%s", Px, id, fcStartsWith(text, "float") && fgNumberDemand(g->c, text, NULL, NULL) ? "true" : "false",
                kind, adapt, arrElem, arrClass, isA, ArrClassMap(g, arrClass), nestedFields);
            const char* first = g->composesDefined ? TArgFirstFn(g, text, id, &sb) : "NULL";   /* (`defined T`, made of it at run time, takes it over) */
            const char* arr = ArrayCompanion(g, text) ? TArgRef(g, fcFmt(g->c, "%s[]", text)) : NULL;
            if (arr) fcBufFmt(&sb, "static const TArg %s;\n", arr + 1);   /* (its element type is this one: each names the other) */
            fcDictPut(bodies, text, (void*)body);
            fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static const TArg %sta_%d = {%s, %s%s};\n", Px, id, CString(g, fgDisplayNested(g, text)), body, arr ? fcFmt(g->c, ", NULL, %s, false, %s", first, arr) : streq0(first, "NULL") ? "" : fcFmt(g->c, ", NULL, %s", first));
        }
    }
    byId = fgByValue(g, g->targListIds);
    for (i = 0; i < byId->count; i++) {
        FcDictEntry* e = (FcDictEntry*)byId->items[i];
        FcList* parts = fgSplit(g->c, (const char*)e->key, '|');
        FcList* refs = fcListNew(g->c);
        int k;
        for (k = 0; k < parts->count; k++) fcListAdd(g->c, refs, (void*)TArgRef(g, (const char*)parts->items[k]));
        fcBufFmt(&sb, "FIRE_MAYBE_UNUSED static const TArg* const %stl_%d[FIRE_TARGS_MAX > %d ? FIRE_TARGS_MAX : %d] = {%s};\n", Px, FC_VALI(e->value) - 1, refs->count, refs->count, fgJoin(g->c, refs, ", "));
    }
    byId = fgByValue(g, g->typeIsOfIds);
    for (i = 0; i < byId->count; i++) {
        FcDictEntry* e = (FcDictEntry*)byId->items[i];
        FcList* names = TypeIsOfNames(g, (const char*)e->key);
        FcList* cs = fcListNew(g->c);
        int k;
        for (k = 0; k < names->count; k++) fcListAdd(g->c, cs, (void*)CString(g, (const char*)names->items[k]));
        fcBufFmt(&sb, "static const char* const %stio_%d[] = {%s, NULL};\n", Px, FC_VALI(e->value) - 1, fgJoin(g->c, cs, ", "));
    }
    fcBufStr(&sb, fcBufDone(g->c, &targOfCode));
    fcBufStr(&sb, fcBufDone(g->c, &viewCode));
    return fcBufDone(g->c, &sb);
}

/* The type of an array of a class or an interface (`Dog pets[]`); -1 for an array of strings, of an enum, of lambdas or of a type without an object type. */
static int ClassArrType(FgGen* g, const char* text) {
    const char* spec = fgAeClassText(g->c, text);
    const FcRtClass* rc;
    int elem;
    if (fgArrKeyIsArray(text) || ArrTextOfParam(text)) return -1;
    rc = DeclaredClass(g, spec);
    if (rc) elem = ObjType(g, rc);
    else { int ofInterface = InterfaceType(g, spec); if (ofInterface == -1) return -1; elem = ofInterface & ~NullableBit; }
    return TypeOf(KindArr, AE_Class | (UnitOfType(elem) + 1) << 8) | NullableBit;
}
/* What an element read from an array of this type is (ClassArrType): an object of the class or undefined; -1 for any other type. */
static int ClassArrElemType(int arrType) {
    int index;
    if (!(BaseKindOfType(arrType) == KindArr && (arrType & TypeNone) == 0 && (UnitOfType(arrType) & 0xFF) == AE_Class)) return -1;
    index = UnitOfType(arrType) >> 8;
    return index > 0 ? TypeOf(KindObj, index - 1) | NullableBit : -1;
}
static const FcRtClass* DeclaredClass(FgGen* g, const char* spec) {
    const char* name = fgSpecSingleName(FG_SPEC(spec));
    return name ? fgClassOf(g, name) : NULL;
}
/* The names a declaration tests with `is of` (each gets an `isof_` function). */
static FcList* IsOfNames(FgGen* g, const char* spec) {
    FgSpec* s = FG_SPEC(spec);
    FcList* l = fcListNew(g->c);
    int a, i;
    for (a = 0; a < s->altCount; a++)
        for (i = 0; i < s->alts[a].count; i++) {
            const FgCond* c = s->alts[a].conds[i];
            const char* n = c->name;
            if (c->isUnit || streq0(n, "int") || streq0(n, "float") || streq0(n, "bool") || streq0(n, "char") || streq0(n, "word") || streq0(n, "string") || streq0(n, "class") || streq0(n, "Exception") || fgLambdaParamsOf(n) >= 0) continue;
            fcListAdd(g->c, l, (void*)n);
        }
    return l;
}
/* Does a value of this static type pass the check of a declaration as it is? */
static bool FitsClassTypeCore(FgGen* g, int type, const char* spec) {
    FgSpec* s = FG_SPEC(spec);
    const char* iface;
    const FcRtClass* rc;
    if (type == TypeUndefined) return s->typeParamIndex < 0;   /* (`T` may stand for `defined Dog`) */
    if (!(s->typeParamIndex < 0 && s->typeArgs == NULL && BaseKindOfType(type) == KindObj && (type & TypeNone) == 0)) return false;
    if ((iface = InterfaceOfType(g, type)) != NULL) return streq0(fgSpecSingleName(s), iface);
    return (rc = DeclaredClass(g, spec)) != NULL && ClassIs(ObjClass(g, type), rc->name);
}
/* A text for a declaration as `string`: nothing is left to check (not even that it lives) */
static bool fgIsTextSpec(FgGen* g, const char* spec) {
    const char* name = fgSpecSingleName(FG_SPEC(spec));
    return name && streq0(name, "string");
}
static bool FitsTextType(FgGen* g, int type, const char* spec) {
    return BaseKindOfType(type) == KindStr && (type & TypeNone) == 0 && !(FG_SPEC(spec)->nonNull && IsNullable(type)) && FG_SPEC(spec)->typeParamIndex < 0 && fgIsTextSpec(g, spec);
}
static bool FitsClassType(FgGen* g, int type, const char* spec) {
    return FG_SPEC(spec)->nonNull ? !IsNullable(type) && type != TypeUndefined && FitsClassTypeCore(g, type, spec) : FitsClassTypeCore(g, type, spec);
}

/* The static return type of a generated function (joined by its `return` instructions; constructors return the object). */
static const char* ReturnKey(FgGen* g, const FgFunc* f) { return fcFmt(g->c, "ret:%s", f->name); }
static int ReturnType(FgGen* g, const FgFunc* f) {
    int type;
    if (f->kind == FK_Ctor) return TypeUnknown;
    if (f->external) return f->proto ? CodeReturnType(g, f->proto) : TypeUnknown;
    return fgVarTypeTry(g, ReturnKey(g, f), &type) ? type : TypeNone;
}

static FcList* ExtensionMethods(FgGen* g, const char* name, int argc);
static int BuiltinMethodsCount(const char* name, int argc);
static bool AnyLambdaFieldClass(FgGen* g, const char* name);
/* The static type of what a dispatcher call `x.name(...)` gives. `known`: the class or interface the static type of `x` names - only the classes that are of it can
 * be asked, an unrelated class with a method of the name does not count; NULL: any class. */
static int DispatchResultType(FgGen* g, const char* name, int argc, const char* known) {
    int result = INT32_MIN, i, k;
    bool open = false;
    if (g->usesActors || OwnMethodIdKind(name, argc) != 0) return TypeUnknown;
    if (LibraryRole) {   /* (a class known here: the number its method is declared to give, an override gives the same - SPEC 5.1) */
        FcRtClass* rc = known ? fgClassOf(g, known) : NULL;
        FcProto* method = rc && !rc->isActor && !FG_OVERLOADED(rc, name, argc) ? FG_FIND(rc, name, argc).proto : NULL;
        int type = method && !method->isStatic ? CodeReturnType(g, method) : TypeUnknown;
        return type != TypeUndefined && type != TypeUnknown && (type & (TypeNone | NullableBit)) == 0 && NumberCallType(type) != 0 ? type : TypeUnknown;
    }
    if (Modular && !known) return TypeUnknown;   /* (a class of a library or a plugin, or a lambda in a field of one) */
    if (!known && (ExtensionMethods(g, name, argc)->count > 0 || BuiltinMethodsCount(name, argc) > 0 || (streq0(name, "GetEnumerator") && argc == 0))) return TypeUnknown;
    if (AnyLambdaFieldClass(g, name)) return TypeUnknown;   /* (`x.name()` calls the lambda in that field: whatever it gives) */
    for (i = 0; i < g->classList->count; i++) {
        FgClassInfo* cls = (FgClassInfo*)g->classList->items[i];
        FcList* methods;
        if (known && !ClassIs(cls->rc, known)) continue;
        methods = MethodsFor(g, cls->rc, name, argc);
        if (known && methods->count == 0) return TypeUnknown;   /* (ToString() of a class without one) */
        for (k = 0; k < methods->count; k++) {
            FcProto* method = (FcProto*)methods->items[k];
            FgFunc* target;
            int type;
            if (!(target = (FgFunc*)fcDictGet(g->funcByProto, method))) {
                if (!Modular) { open = true; continue; }   /* (RegisterTargets makes it: the next round knows) */
                type = CodeReturnType(g, method);   /* (a method of a library: it has no function here) */
                if (type == TypeUndefined && g->openWorld) return TypeUnknown;   /* (a plugin may replace a method that gives nothing by one of any result: SPEC 5.1) */
            }
            else type = ReturnType(g, target);
            if (type == TypeUnknown) return TypeUnknown;
            result = result != INT32_MIN ? JoinTypes(result, type) : type;
            if (result == TypeUnknown) return TypeUnknown;
        }
    }
    return result != INT32_MIN ? result : open ? TypeNone : TypeUnknown;
}

/* A whole number the program's int holds as it is. */
static bool FitsProgramInt(FgGen* g, int64_t v) { return g->program->intWidth >= 64 || (g->program->intWidth == 32 && v >= INT32_MIN && v <= INT32_MAX); }
/* The type a constant gives a stack slot (constants carry no bit width in the generated code). */
static int TypeOfConstant(FgGen* g, const FcConst* c) {
    switch (c->kind) {
        case CK_Int:
            if (c->en != NULL) return EnumType(g, c->en->name);
            return TypeOf(KindInt, UnitId(g, c->unit)) | (c->wide == 0 && FitsProgramInt(g, c->i) ? NarrowBit : 0);
        case CK_Float: return TypeOf(KindFloat, UnitId(g, c->unit));
        case CK_Bool: return TypeOf(KindBool, 0);
        case CK_Word: return TypeOf(KindWord, 0);
        case CK_Undefined: return TypeUndefined;
        case CK_String: return TypeOf(KindStr, 0);
        case CK_Char: return TypeOf(KindChar, 0);
        default: return TypeUnknown;
    }
}

static bool IsNarrowIntType(int type) { return KindOfType(type) == KindInt && (type & NarrowBit) != 0; }
static const char* ScalarCType(int kind) { return kind == KindBool ? "bool" : kind == KindWord ? "FireWord" : kind == KindFloat ? "Real" : "FireInt"; }
/* A variable that is a C FireInt (Ebene 2) */
static bool ScalarVarOf(FgGen* g, FgFunc* f, const char* v);
static const char* ScalarVarCType(FgGen* g, FgFunc* f, const char* v) {
    int type;
    return fgVarTypeTry(g, VarKey(g, f, v), &type) ? ScalarCType(KindOfType(type)) : "FireInt";
}

/* ---- Whole program ---- */
/* ExtendableKinds: (the BaseTypeExtensions class, the C kind) */
static const char* const ExtendableKinds[][2] = { {"$string", "K_String"}, {"$char", "K_Char"}, {"$int", "K_Int"}, {"$float", "K_Float"}, {"$bool", "K_Bool"}, {"$array", "K_Array"},
    {"$array", "K_Buffer"} };   /* (`class extends T[]` is the extension of buffers too, docs/spec/ARRAY_EXTENSIONS.md) */

/* The C type of a parameter or result of an `extern` function */
static const char* ExternCType(FgGen* g, const FcTypeRef* t, const char* name) {
    if (t->pointerDepth > 0) return "void*";
    if (streq0(t->baseName, "bool")) return "bool";
    if (streq0(t->baseName, "int")) return t->bitWidth == 8 ? "int8_t" : t->bitWidth == 16 ? "int16_t" : t->bitWidth == 32 ? "int32_t" : t->bitWidth == 64 ? "int64_t" : "intptr_t";
    if (streq0(t->baseName, "float")) return t->bitWidth == 32 ? "float" : "double";
    if (streq0(t->baseName, "char")) return "fire_char16";
    if (streq0(t->baseName, "string")) return "const char*";
    FG_NOTSUP("extern function '%s': the type '%s' cannot be passed to C (supported: bool/int/float/char/string/pointer)", name, t->baseName);
}

/* ---- `inline c` (ROADMAP 13.2) ---- */
static bool IsInlineBytes(const FcTypeRef* t) { return streq0(t->baseName, "int") && t->bitWidth == 8 && t->pointerDepth == 0 && t->arrayRank == 1; }
static const char* InlineCType(FgGen* g, const FcTypeRef* t) {
    if (t->pointerDepth > 0) return "void*";
    if (IsInlineBytes(t)) return "uint8_t*";
    if (streq0(t->baseName, "int")) return t->bitWidth == 8 || t->bitWidth == 16 || t->bitWidth == 32 || t->bitWidth == 64 ? fcFmt(g->c, "%sint%d_t", t->isUnsigned ? "u" : "", t->bitWidth) : "FireInt";
    if (streq0(t->baseName, "float")) return t->bitWidth == 32 ? "float" : t->bitWidth == 64 ? "double" : "Real";
    if (streq0(t->baseName, "bool")) return "bool";
    if (streq0(t->baseName, "char")) return "uint32_t";
    if (streq0(t->baseName, "string")) return "const char*";
    if (streq0(t->baseName, "any")) return "Value";
    FG_NOTSUP("inline C: the type '%s' has no C type", t->baseName);
}
static bool InlineReturnsNothing(const FcExternSig* sig) { return !sig->returnType || (streq0(sig->returnType->baseName, "undefined") && sig->returnType->pointerDepth == 0); }
#define LineResetMarker "//@@fire-line-reset@@"
static const char* InlineCFunctions(FgGen* g) {
    FcBuf protos = {0};
    FcBuf defs = {0};
    FcList* names = fcListCopy(g->c, g->program->program->externNames);
    FcList* order = fcListNew(g->c);
    int i, k;
    fcBufStr(&protos, "");
    fcBufStr(&defs, "");
    /* OrderBy(e => e.Key, StringComparer.Ordinal) of the ExternSignatures (names are unique) */
    for (i = 0; i < names->count; i++) fcListAdd(g->c, order, FC_IVAL(i));
    for (i = 1; i < order->count; i++)
        for (k = i; k > 0 && strcmp((const char*)names->items[FC_VALI(order->items[k - 1])], (const char*)names->items[FC_VALI(order->items[k])]) > 0; k--) {
            void* t = order->items[k]; order->items[k] = order->items[k - 1]; order->items[k - 1] = t;
        }
    for (i = 0; i < order->count; i++) {
        int at = FC_VALI(order->items[i]);
        const char* name = (const char*)names->items[at];
        const FcExternSig* sig = (const FcExternSig*)g->program->program->externSigs->items[at];
        FcList* ps;
        const char* head;
        if (!sig->inlineC) continue;
        ps = fcListNew(g->c);
        for (k = 0; k < sig->paramTypes->count; k++) {
            const FcTypeRef* t = (const FcTypeRef*)sig->paramTypes->items[k];
            const char* pn = (const char*)sig->paramNames->items[k];
            fcListAdd(g->c, ps, (void*)fcFmt(g->c, "%s %s", InlineCType(g, t), pn));
            if (IsInlineBytes(t)) fcListAdd(g->c, ps, (void*)fcFmt(g->c, "FireLen %s_length", pn));
        }
        head = fcFmt(g->c, "static FIRE_MAYBE_UNUSED %s fire_inl_%s(%s)", InlineReturnsNothing(sig) ? "void" : InlineCType(g, sig->returnType), Mangle(g, name), ps->count == 0 ? "void" : fgJoin(g->c, ps, ", "));
        fcBufFmt(&protos, "%s;\n", head);
        fcBufFmt(&defs, "%s {   /* inline c %s */\n", head, name);
        fcBufFmt(&defs, "#line %d %s\n", sig->inlineLine, LineFileLiteral(g, sig->inlineSource));
        fcBufStr(&defs, sig->inlineC);
        fcBufChar(&defs, '\n');
        fcBufStr(&defs, LineResetMarker "\n");
        fcBufStr(&defs, "}\n");
    }
    return fcFmt(g->c, "/* ---- inline c: the functions with a C body (called as fire_inl_<name>) ---- */\n%s%s", fcBufDone(g->c, &protos), fcBufDone(g->c, &defs));
}

/* ---- Access modifiers (SPEC 5.7) ---- */
static const char* DescribeAccess(int access) { return access == ACC_Private ? "private" : access == ACC_Protected ? "protected" : "public"; }
/* May code of the class `caller` (NULL: top-level code) use a member that `declaring` declares with this access? */
static bool AccessAllowed(const FcRtClass* caller, const FcRtClass* declaring, int access) {
    const FcRtClass* rc;
    if (access == ACC_Public) return true;
    if (!caller) return false;
    if (streq0(caller->name, "__Tests")) return true;   /* (the driver of `forge test` calls the tests whatever their access, SPEC 5.1 "Access") */
    if (access == ACC_Private) return streq0(caller->name, declaring->name);
    for (rc = caller; rc; rc = rc->base) if (streq0(rc->name, declaring->name)) return true;
    return false;
}
/* The class of the code of this function as a number for the checks at run time (no class: all ones). */
static const char* CallerId(FgGen* g, FgFunc* f) { return f->chunk->ownerClass && CheckAccess ? ClassIdExpr(g, RegisterClass(g, f->chunk->ownerClass->name)) : "0xFFFFFFFFu"; }
static bool RestrictedMethodName(FgGen* g, const char* name) {
    void* known;
    bool restricted = false;
    if (!CheckAccess) return false;
    if (fcDictTry(g->restrictedMethods, name, &known)) return FC_VALI(known) == 1;
    FC_DICT_EACH(g->program->program->classes, e) {
        FcList* list = (FcList*)fcDictGet(((FcRtClass*)e->value)->methods, name);
        int i;
        if (list) for (i = 0; i < list->count && !restricted; i++) { int a = ((FcProto*)list->items[i])->access; if (a >= 0 && a != ACC_Public) restricted = true; }
        if (restricted) break;
    }
    fcDictPut(g->restrictedMethods, fcStr(g->c, name), FC_IVAL(restricted ? 1 : 2));
    return restricted;
}
/* Is some field (or property accessor) of this name private or protected somewhere? */
static bool RestrictedField(FgGen* g, const char* name) {
    void* known;
    bool restricted = false;
    if (!CheckAccess) return false;
    if (fcDictTry(g->restrictedFields, name, &known)) return FC_VALI(known) == 1;
    FC_DICT_EACH(g->program->program->classes, e) { FcFieldInfo* info = fgOwnField((FcRtClass*)e->value, name); if (info && info->access != ACC_Public) { restricted = true; break; } }
    if (!restricted) restricted = RestrictedMethodName(g, fcFmt(g->c, "get_%s", name)) || RestrictedMethodName(g, fcFmt(g->c, "set_%s", name));
    fcDictPut(g->restrictedFields, fcStr(g->c, name), FC_IVAL(restricted ? 1 : 2));
    return restricted;
}
/* The condition (over `caller`) under which the member may be used, empty when everybody may. */
static const char* AllowedExpr(FgGen* g, const FcRtClass* declaring, int access);
/* The statement that refuses a member that is not public (`leave`: what ends the function then, `return Undef()`), empty when everybody may. With modules the runtime
 * asks and throws (fireRefused): only the comparison with the class itself stands in the code. */
static const char* RefuseUnless(FgGen* g, const FcRtClass* declaring, int access, const char* textC, const char* leave) {
    if (access == ACC_Public) return "";
    if (Modular) return access == ACC_Private ? fcFmt(g->c, "if (FIRE_UNLIKELY(caller != %s) && fireRefused(caller, NULL, %s)) %s; ", ClassIdExpr(g, RegisterClass(g, declaring->name)), textC, leave)
                                              : fcFmt(g->c, "if (fireRefused(caller, %s, %s)) %s; ", CString(g, declaring->name), textC, leave);
    return fcFmt(g->c, "if (!%s) { accessDenied(%s); %s; } ", AllowedExpr(g, declaring, access), textC, leave);
}
static const char* AllowedExpr(FgGen* g, const FcRtClass* declaring, int access) {
    FcList* ids;
    int i;
    if (access == ACC_Public) return "";
    /* (with modules a caller may be a class of another module: private is the declaring class, protected a class derived from it - asked at run time) */
    if (Modular) return access == ACC_Private ? fcFmt(g->c, "(caller == %s || fireClassIsSub(caller, \"__Tests\"))", ClassIdExpr(g, RegisterClass(g, declaring->name)))
                                              : fcFmt(g->c, "(fireClassIsSub(caller, %s) || fireClassIsSub(caller, \"__Tests\"))", CString(g, declaring->name));
    ids = fcListNew(g->c);
    for (i = 0; i < g->classList->count; i++) {
        FgClassInfo* c = (FgClassInfo*)g->classList->items[i];
        if (AccessAllowed(c->rc, declaring, access)) fcListAdd(g->c, ids, (void*)fcFmt(g->c, "caller == %d", c->id));
    }
    return ids->count == 0 ? "false" : fcFmt(g->c, "(%s)", fgJoin(g->c, ids, " || "));
}
static bool FieldHasList(FgGen* g, const char* name) { return Modular || HasProperty(g, name); }
static bool FieldHasCaller(FgGen* g, const char* name) { return Modular || RestrictedField(g, name); }
/* The extra arguments of a field helper: the scope list when a class has a property of that name, the caller's class when the name is restricted. */
static const char* FieldTail(FgGen* g, const char* name, FgFunc* f, const char* list) {
    return fcFmt(g->c, "%s%s", FieldHasList(g, name) ? fcFmt(g->c, ", %s", list) : "", FieldHasCaller(g, name) ? fcFmt(g->c, ", %s", CallerId(g, f)) : "");
}

/* Is the function a method of a base-type extension (`class extends string`)? */
static bool IsExtensionMethod(FgGen* g, const FcProto* proto) {
    size_t k;
    if (!proto) return false;
    if (!g->extensionProtos) {
        fgPermIn(g);   /* (made once, for the whole generation) */
        g->extensionProtos = fcDictNew(g->c, FC_KEY_PTR);
        for (k = 0; k < sizeof ExtendableKinds / sizeof ExtendableKinds[0]; k++) {
            FcRtClass* rc = fgClassOf(g, ExtendableKinds[k][0]);
            if (!rc) continue;
            FC_DICT_EACH(rc->methods, m) { FcList* l = (FcList*)m->value; int i; for (i = 0; i < l->count; i++) fcSetAdd(g->extensionProtos, l->items[i]); }
        }
        fgPermOut(g);
    }
    return fcDictHas(g->extensionProtos, proto);
}
/* The methods of a base-type extension for this name, per kind of receiver. */
typedef struct FgExtension { const char* cpp; FcProto* proto; const FcRtClass* rc; } FgExtension;
static FcList* ExtensionMethods(FgGen* g, const char* name, int argc) {
    FcList* l = fcListNew(g->c);
    size_t k;
    for (k = 0; k < sizeof ExtendableKinds / sizeof ExtendableKinds[0]; k++) {
        FcRtClass* rc = fgClassOf(g, ExtendableKinds[k][0]);
        FcProto* proto;
        FgExtension* x;
        if (!rc || !(proto = FG_FIND(rc, name, argc).proto)) continue;
        x = (FgExtension*)fcAlloc(g->c, sizeof *x);
        x->cpp = ExtendableKinds[k][1]; x->proto = proto; x->rc = rc;
        fcListAdd(g->c, l, x);
    }
    return l;
}

/* The runtime enum of a built-in ownership method (SPEC 2.2), or NULL. */
static const char* OwnMethodId(const char* name, int argc) {
    const char* n = fcStartsWith(name, "try") ? name + 3 : name;
    if (streq0(n, "TakeLocal") && (argc == 0 || argc == 1)) return "OM_TakeLocal";
    if (streq0(n, "TakeUpwards") && (argc == 0 || argc == 1)) return "OM_TakeUpwards";
    if (streq0(n, "TakeGlobal") && argc >= 0 && argc <= 2) return "OM_TakeGlobal";
    if (streq0(n, "TakeTo") && (argc == 1 || argc == 2)) return "OM_TakeTo";
    return NULL;
}
static int OwnMethodIdKind(const char* name, int argc) { return OwnMethodId(name, argc) ? 1 : 0; }
/* Has the class (or a base) a field, a property accessor or a method of this name (as the VM asks it in vm_reflect.c)? */
static bool ClassHasMember(FgGen* g, const FcRtClass* rc, const char* name) {
    if (fcListHasStr(FG_NAMES(rc), name) || fgFindMethod(g->c, g->rtCands, rc, fcFmt(FG_TMP, "get_%s", name), 0) || fgFindMethod(g->c, g->rtCands, rc, fcFmt(FG_TMP, "set_%s", name), 1)) return true;
    return fgHasMethodNamed(rc, name);
}
static bool OwnMethodIsTry(const char* name) { return fcStartsWith(name, "tryTake"); }
/* The ownership method takes the target as its first argument (`TakeTo(obj)`), and optionally a `Takes` mode after it. */
static int OwnMethodBaseArgs(const char* ownId) { return streq0(ownId, "OM_TakeTo") ? 1 : 0; }
static bool AnyClassHasMethod(FgGen* g, const char* name, int argc) {
    int i;
    if (LibraryRole) {
        /* (a library: the classes it sees - an ownership method of a class of the program goes unnoticed) */
        FC_DICT_EACH(g->program->program->classes, e) if (FG_FIND((FcRtClass*)e->value, name, argc).proto) return true;
        return false;
    }
    for (i = 0; i < g->classList->count; i++) if (FG_FIND(((FgClassInfo*)g->classList->items[i])->rc, name, argc).proto) return true;
    return false;
}

/* ---- the natives of the packages ---- */
typedef struct FgNativeThunk { int index, argc; bool needsList; } FgNativeThunk;
/* The name of the C function that calls the C++ native `cppFunction`. */
static const char* NativeThunk(FgGen* g, const char* cppFunction, int argc, bool needsList) {
    FgNativeThunk* t = (FgNativeThunk*)fcDictGet(g->nativeThunks, cppFunction);
    if (!t) {
        fgPermIn(g);
        t = (FgNativeThunk*)fcAlloc(g->c, sizeof *t);
        t->index = fcDictCount(g->nativeThunks); t->argc = argc; t->needsList = needsList;
        fcDictPut(g->nativeThunks, cppFunction, t);
        fgPermOut(g);
    }
    return fcFmt(g->c, "fire_nat_%s%d", Px, t->index);
}
/* The parameters of a thunk (`Value a0, ..., OwnList* list`). */
static const char* ThunkParams(FgGen* g, int argc, bool needsList) {
    FcList* l;
    int i;
    if (argc == 0 && !needsList) return "void";
    l = fcListNew(g->c);
    for (i = 0; i < argc; i++) fcListAdd(g->c, l, (void*)fcFmt(g->c, "Value a%d", i));
    if (needsList) fcListAdd(g->c, l, (void*)"OwnList* list");
    return fgJoin(g->c, l, ", ");
}
/* (the packages of the program: what CollectPackages finds) */
typedef struct FgPkgImportKey { FgInstImport* import; const char* key; } FgPkgImportKey;
typedef struct FgPkgNative { int argc; const char* function; bool needsList, returnsReference, host, throws, isC; const char* returns; FgPkgFn* fn; } FgPkgNative;
/* the keys of the platform of the target: its platform package and its name */
static FcList* fgPlatformKeys(FgGen* g) { FcList* l = fcListNew(g->c); fcListAdd(g->c, l, (void*)g->target->platform); fcListAdd(g->c, l, (void*)g->target->name); return l; }
/* The lock of the package of a native in a program with fire threads: its index in `fire_pkgM`, -1 for none (no threads, or `"threadSafe": true`). */
static int PkgLock(FgGen* g, const char* native) {
    const char* key;
    void* v;
    int i;
    if (!g->usesThreads || !(key = (const char*)fcDictGet(g->nativeImportOf, native))) return -1;
    for (i = 0; i < g->packageImports->count; i++) {
        FgPkgImportKey* p = (FgPkgImportKey*)g->packageImports->items[i];
        if (streq0(p->key, key)) { if (p->import->native && p->import->native->threadSafe) return -1; break; }
    }
    if (fcDictTry(g->pkgLocks, key, &v)) return FC_VALI(v) - 1;
    fcDictPut(g->pkgLocks, key, FC_IVAL(fcDictCount(g->pkgLocks) + 1));
    g->version++;
    return fcDictCount(g->pkgLocks) - 1;
}
/* The lock `index` (PkgLock) of the package of a native, as FIRE_PKG_ENTER takes it: `fire_pkgM[i]`; with modules the runtime's lock of the package by its
 * import key (each module keeps its number in `fire_pkgL` - fire_rt.h FIRE_PKG_NAMED). */
static const char* PkgLockRef(FgGen* g, int index, const char* native) {
    if (Modular) return fcFmt(g->c, "FIRE_PKG_NAMED(%sfire_pkgL[%d], %s)", Px, index, CString(g, (const char*)fcDictGet(g->nativeImportOf, native)));
    return fcFmt(g->c, "fire_pkgM[%d]", index);
}
/* A module (the program, a library) whose natives of packages take their package's lock (fire threads, without the GIL): the words that keep the numbers of
 * the runtime's locks it uses (fire_rt.h FIRE_PKG_NAMED, PkgLockRef); nothing without such a native. */
static const char* ModulePkgLocks(FgGen* g) {
    int n = fcDictCount(g->pkgLocks), i;
    const char** keys;
    FcBuf sb = {0};
    if (n == 0) return "";
    keys = (const char**)fcAlloc(g->c, sizeof(const char*) * (size_t)n);
    FC_DICT_EACH(g->pkgLocks, e) keys[FC_VALI(e->value) - 1] = (const char*)e->key;
    fcBufFmt(&sb, "#ifdef FIRE_NO_GIL\nstatic fire_atomic32 %sfire_pkgL[%d];   // ", Px, n);
    for (i = 0; i < n; i++) fcBufFmt(&sb, "%s%s", i > 0 ? ", " : "", keys[i]);
    fcBufStr(&sb, "\n#endif\n");
    return fcBufDone(g->c, &sb);
}
/* Looks at the imports of packages the program uses: their native functions, and whether the target is one the C++ source is written for. */
static void CollectPackages(FgGen* g, FcStore* store) {
    FcDict* keySet = fcDictNew(g->c, FC_KEY_STR);
    FcList* keys;
    FcList* platformKeys = fgPlatformKeys(g);
    int i, k;
    FC_DICT_EACH(g->program->nativeImports, e) if (fcStartsWith((const char*)e->key, "pkg:")) fcSetAdd(keySet, e->key);
    keys = fgSortedKeys(g->c, keySet, true);
    for (i = 0; i < keys->count; i++) {
        const char* key = (const char*)keys->items[i];
        FcPkgImport* pi = fcStoreFindKey(g->c, store, key);
        FgInstImport* import;
        FgPkgImportKey* pk;
        FgPkgNativeM* native;
        if (!pi) FG_NOTSUP("the import '%s' belongs to a package that is not installed (`ember list`)", key + 4);
        import = fgInstalledImport(g->c, g->instImports, pi);
        pk = (FgPkgImportKey*)fcAlloc(g->c, sizeof *pk);
        pk->import = import; pk->key = key;
        fcListAdd(g->c, g->packageImports, pk);
        native = import->native;
        if (!native) continue;
        if (!fgSupportsAny(native, platformKeys))
            FG_NOTSUP("the package '%s' (import '%s') has native code for %s, not for the platform '%s' of the target '%s'", import->pkgName, import->name, fgJoin(g->c, native->platforms, ", "), g->target->platform, g->target->name);
        if (fgSourcesFor(g->c, native, platformKeys, false)->count == 0)
            FG_NOTSUP("the package '%s' (import '%s') has no C++ source for the target '%s' (platform '%s')", import->pkgName, import->name, g->target->name, g->target->platform);
        for (k = 0; k < native->functions->count; k++) {
            FgPkgFn* fn = (FgPkgFn*)native->functions->items[k];
            if (fn->parameters && (!native->isC || fn->parameters->count != fn->arguments))
                FG_NOTSUP("the native '%s' of the package '%s' lists %d parameter type(s) for %d argument(s)%s", fn->name, import->pkgName, fn->parameters->count, fn->arguments, native->isC ? "" : " - typed functions (\"parameters\") are for packages in C");
            if (!fcDictHas(g->packageNatives, fn->name)) {
                FgPkgNative* pn = (FgPkgNative*)fcAlloc(g->c, sizeof *pn);
                pn->argc = fn->arguments; pn->function = fgPkgFnSymbol(fn); pn->needsList = fn->needsList; pn->returnsReference = fn->returnsReference; pn->host = fn->host;
                pn->throws = native->exceptions->count > 0; pn->isC = native->isC; pn->returns = fn->returns ? fgTrim(g->c, fn->returns) : NULL; pn->fn = fn;
                fcDictPut(g->packageNatives, fn->name, pn);
            }
            if (!fcDictHas(g->nativeImportOf, fn->name)) fcDictPut(g->nativeImportOf, fn->name, (void*)key);
        }
        for (k = 0; k < native->exceptions->count; k++) if (!fcListHasStr(g->errorClasses, (const char*)native->exceptions->items[k])) fcListAdd(g->c, g->errorClasses, native->exceptions->items[k]);
    }
}

/* BridgeOf: the natives of the display that a package declares in `native.bridge` (graphics, windows), by their name without `prefix` (-> FgPkgFn*) */
static FcDict* BridgeOf(FgGen* g, const char* import, const char* prefix) {
    const char* key = fcFmt(g->c, "bridge\x01%s", import);
    FcDict* natives = (FcDict*)fcDictGet(g->bridgeCache, key);
    FcPkgImport* pi;
    FgInstImport* found;
    int i;
    if (natives) return natives;
    fgPermIn(g);   /* (a cache of the whole generation) */
    natives = fcDictNew(g->c, FC_KEY_STR);
    if ((pi = fcStoreFindImport(g->c, g->store, import)) != NULL && (found = fgInstalledImport(g->c, g->instImports, pi))->native)
        for (i = 0; i < found->native->bridge->count; i++) {
            FgPkgFn* fn = (FgPkgFn*)found->native->bridge->items[i];
            if (!fcStartsWith(fn->name, prefix)) continue;
            fcDictPut(natives, fn->name + strlen(prefix), fn);
        }
    fcDictPut(g->bridgeCache, key, natives);
    fgPermOut(g);
    return natives;
}
/* The C of an import the compiler knows itself (`graphics`, `windows`): the source of the standard package, put into the generated file like that of any package. */
static void AppendStandardNatives(FgGen* g, FcBuf* sb, const char* import) {
    FgInstImport* found = NULL;
    FcList* texts;
    int i;
    fcSetAdd(g->standardNativesWritten, fcAsciiLower(g->c, import));
    if (!g->store->loaded) fcStoreLoad(g->c, g->store);
    for (i = 0; i < g->store->imports->count && !found; i++) {
        FcPkgImport* pi = (FcPkgImport*)g->store->imports->items[i];
        FgInstImport* x;
        if (!fcAsciiIEq(pi->name, import)) continue;
        x = fgInstalledImport(g->c, g->instImports, pi);
        if (x->native) found = x;
    }
    if (!found) FG_NOTSUP("the standard package 'fire-%s' with the C of `#import \"%s\"` is not installed (start ember or spark once)", import, import);
    texts = fgReadNativeSources(g->c, g->instImports, g->store, found, fgPlatformKeys(g));
    for (i = 0; i < texts->count; i++) {
        FgNamedText* t = (FgNamedText*)texts->items[i];
        fcBufFmt(sb, "// ---- %s %s, import \"%s\": %s\n", found->pkgName, found->pkgVersion, import, t->name);
        if (g->program->intWidth < 64) fcBufStr(sb, "#undef FIRE_INT_U\n#undef FIRE_INT_1\n#define FIRE_INT_U IntNativeU\n#define FIRE_INT_1 IntNative\n");   /* (its ints are native ones, like fgPackageNativeText) */
        fcBufFmt(sb, "%s\n", t->text);
        if (g->program->intWidth < 64) fcBufStr(sb, "#undef FIRE_INT_U\n#undef FIRE_INT_1\n#define FIRE_INT_U fire_IntU\n#define FIRE_INT_1 fire_Int1\n");
        fcBufFmt(sb, "// ---- end of %s\n", t->name);
    }
}

/* ---- units of a demand ---- */
/* Unit.Parse of a demand: a text that starts with the mark of an encoded unit (`§in§m:1§0.0254§0§§`) is that unit (Unit.DecodeDemand), every other text Unit.Parse */
#define FG_DEMAND_MARK "\xC2\xA7"
static const FcU* fgDemandUnitParse(FcCtx* c, const char* text) {
    if (fcStartsWith(text, FG_DEMAND_MARK)) {
        FcList* parts = fgSplitStr(c, text, FG_DEMAND_MARK);   /* "", symbol, dimensions, scale, offset, converter, unitless converter */
        FcUnit u;
        FcList* dims;
        int i;
        memset(&u, 0, sizeof u);
        dims = fgSplit(c, (const char*)parts->items[2], ',');
        for (i = 0; i < dims->count; i++) {
            const char* entry = (const char*)dims->items[i];
            const char* colon = strrchr(entry, ':');
            if (!*entry || !colon) continue;
            fcUnitAddDim(&u, fcStrN(c, entry, (size_t)(colon - entry)), atoi(colon + 1));
        }
        u.scale = strtod((const char*)parts->items[3], NULL);
        u.offset = strtod((const char*)parts->items[4], NULL);
        u.converter = *(const char*)parts->items[5] ? (const char*)parts->items[5] : NULL;
        u.unitlessConverter = parts->count > 6 && *(const char*)parts->items[6] ? (const char*)parts->items[6] : NULL;
        return fcUNew(c, &u, (const char*)parts->items[1]);
    }
    return fcUParse(c, text);
}
/* The unit a unit declaration names: `mm`, or of `any m` the `m` (Value.AdaptToUnit). */
static const FcU* DemandUnit(FgGen* g, const char* demand) {
    demand = fgTrimStart(demand, '#');
    return fgDemandUnitParse(g->c, fcStartsWith(demand, "any ") ? demand + 4 : demand);
}
/* Unit.DemandDisplay */
static const char* UnitDemandDisplay(FgGen* g, const char* demand) {
    demand = fgTrimStart(demand, '#');
    if (fcStartsWith(demand, "any ")) return fcFmt(g->c, "any %s", UnitDemandDisplay(g, demand + 4));
    return fcStartsWith(demand, FG_DEMAND_MARK) ? (const char*)fgSplitStr(g->c, demand, FG_DEMAND_MARK)->items[1] : demand;
}

static int ArrClassId(FgGen* g, const char* text);
static const char* ArrClassDisplay(FgGen* g, const char* text);
/* The unit arguments of typeArray/newTypedArray for a unit demand (NULL: none) - and TU_DEFINED for the code of a defined array. */
static const char* TypeArrayUnitArgsOf(FgGen* g, const char* demand, int elemCode) {
    int defined = fgAeFlags(elemCode);
    const char* unit;
    bool dimensionOnly;
    if (fgAeTypeOf(elemCode) == AE_Class && demand) {
        int id = ArrClassId(g, demand);
        return fcFmt(g->c, "%s, %d, %s", ArrClassC(g, id), 16 | defined, Constant(g, fcMakeString(g->c, ArrClassDisplay(g, demand))));
    }
    if (!demand) return fcFmt(g->c, "0, %d, %s", defined, Constant(g, fcMakeString(g->c, "(no unit)")));
    unit = fgTrimStart(demand, '#');
    if (((fgAeTypeOf(elemCode) >= AE_I8 && fgAeTypeOf(elemCode) <= AE_F64) || fgAeTypeOf(elemCode) == AE_W64) && !strstr(demand, FG_DEMAND_MARK)) {   /* (`T` of such an array: ArrayTArgOf) */
        const char* targ;
        const char* number;
        fgPermIn(g);   /* (kept until the end: this can be the chunk of a function, whose texts go) */
        targ = fcFmt(g->c, "%s:%s", ArrNumberTArg(fgAeTypeOf(elemCode)), unit);
        number = fcStartsWith(unit, "any ") ? unit + 4 : unit;
        if (streq0(unit, "any")) fcDictPut(g->arrUnitTArgs, targ, (void*)fcFmt(g->c, "t_->elem == %d && (t_->flags & TU_ANY)", fgAeTypeOf(elemCode)));
        else fcDictPut(g->arrUnitTArgs, targ, (void*)fcFmt(g->c, "t_->elem == %d && !(t_->flags & TU_ANY) && %s(t_->flags & TU_DIMONLY) && t_->unit == %s", fgAeTypeOf(elemCode), number == unit ? "!" : "",
            UnitC(g, UnitId(g, DemandUnit(g, number)))));
        fgPermOut(g);
    }
    if (streq0(unit, "any")) return fcFmt(g->c, "0, %d, %s", 4 | defined, Constant(g, fcMakeString(g->c, "any")));
    dimensionOnly = fcStartsWith(unit, "any ");
    {
        const char* unitC = UnitC(g, UnitId(g, DemandUnit(g, unit)));
        return fcFmt(g->c, "%s, %d, %s", unitC, (dimensionOnly ? 3 : 1) | defined, Constant(g, fcMakeString(g->c, UnitDemandDisplay(g, unit))));
    }
}
/* ---- Arrays of arrays (`int[][]`; DECISIONS Nachtrag 22.12.2026 (2)): an entry of g_arrClasses whose key is `[<ArrayElem code>]<text>`, the TypeArray operands
 * of the arrays that are its elements ("[4]" arrays of int, "[13]Dog..." arrays of Dog, "[13][4]" arrays of arrays of int) - the same keys as the VM's
 * (vmArrClassOf). ---- */
/* the element type of an array of a class as the messages name it: with the type arguments of a generic class ("List<int>") */
static const char* ArrClassDisplay(FgGen* g, const char* text) {
    FgSpec* spec;
    if (fgArrKeyIsArray(text)) {
        int code = fgArrKeyCode(text) & 0x3F;
        const char* rest = fgArrKeyRest(text);
        const char* unit;
        if (fgArrKeyCode(text) & 0x80) {   /* (`frozen int xs[][]`: the rows are frozen too, the text says it once) */
            const char* plain = ArrClassDisplay(g, fcFmt(g->c, "[%d]%s", code, rest ? rest : ""));
            return fcStartsWith(plain, "frozen ") ? plain : fcFmt(g->c, "frozen %s", plain);
        }
        if (code == AE_Class) return fcFmt(g->c, "%s[]", rest ? ArrClassDisplay(g, rest) : "any");
        if (code == AE_U8) return "byte[]";
        if (code == AE_Word) return "word[]";
        unit = rest ? fgTrimStart(rest, '#') : NULL;
        {
            static const char* const names[] = { "any", "int[8]", "int[16]", "int[32]", "int", "float[8]", "float[16]", "float[32]", "float", "bool", "char" };
            const char* base = code >= 1 && code <= 10 ? names[code] : code == AE_W64 ? "int[64]" : "any";
            return unit ? fcFmt(g->c, "%s:%s[]", base, unit) : fcFmt(g->c, "%s[]", base);
        }
    }
    spec = FG_SPEC(fgAeClassText(g->c, text));
    if (spec->typeArgs && spec->typeArgs->count > 0) {
        FcBuf b = {0};
        int i;
        fcBufStr(&b, spec->display);
        fcBufChar(&b, '<');
        for (i = 0; i < spec->typeArgs->count; i++) { const char* a = (const char*)spec->typeArgs->items[i]; if (i) fcBufStr(&b, ", "); fcBufStr(&b, a && *a ? (strpbrk(a, "!~") ? fgDisplayNested(g, a) : fgDisplayOf(g->c, a)) : "any"); }
        fcBufChar(&b, '>');
        return fcBufDone(g->c, &b);
    }
    return spec->display;
}
/* `List<T> ls[]` (feature level 12): the text of an array whose elements name a type parameter in their type arguments, or have one that is not known (an empty
 * one) - vmArrTextOfParam of the VM */
static bool ArrTextOfParam(const char* text) {
    const char* s = text && text[0] != '[' ? strchr(text, DT_TypeArgsMark) : NULL;
    if (!s) return false;
    if (strchr(s, '$')) return true;
    for (; *s; s++) if ((*s == DT_TypeArgsMark || *s == DT_TypeArgSep[0]) && (!s[1] || s[1] == DT_TypeArgSep[0])) return true;
    return false;
}
/* ... the value `v` typed by it: the element type made of what the type parameters stand for (`callTArgs` of the call, `owner` of the object), typeArrayOfTArgAt.
 * `rest`: the mode, the list of a copy, the list of the call */
static const char* TypeArrayOfParamText(FgGen* g, const char* v, const char* text, int elemCode, const char* callTArgs, FgOwner owner, const char* rest) {
    FgSpec* spec = FG_SPEC(text);
    const char* head = fgSpecSingleName(spec);
    FgDollarAround around;
    FcBuf args = {0};
    FcBuf anyText = {0};
    bool open = false;   /* (a type argument can be unknown where the code runs: then the element type the array has is asked for) */
    int i;
    fcBufStr(&args, "");
    around.callTArgs = callTArgs; around.owner = owner;
    if (streq0(head, FC_ArraysOfParam)) {   /* (`T a[][]`: an array of the type argument `T[]`) */
        around.open = true;
        return fcFmt(g->c, "typeArrayOfArraysAt(%s, %s, %s)", v, TArgText(TokenCExpr(g, (const char*)spec->typeArgs->items[0], DollarAround, &around)), rest);
    }
    if (fcStartsWith(head, "lambda/")) {   /* (`undefined lambda<T> l[]`; not known: an array of lambdas with so many parameters) */
        around.open = false;
        for (i = 0; i < spec->typeArgs->count; i++) fcBufFmt(&args, "%c%s", i ? ',' : '<', (const char*)spec->typeArgs->items[i]);
        return fcFmt(g->c, "typeArrayOfTArgAt(%s, %s, NULL, 0, %d, %s)", v, TArgText(TokenCExpr(g, fcFmt(g->c, "%s%s>", head, fcBufDone(g->c, &args)), DollarAround, &around)), fgAeFlags(elemCode), rest);
    }
    for (i = 0; i < spec->typeArgs->count; i++) {
        const char* t = (const char*)spec->typeArgs->items[i];
        around.open = *t != '$' || t[strlen(t) - 1] == '@' || !owner.obj;
        if (!*t || (strchr(t, '$') && around.open)) open = true;
        fcBufFmt(&anyText, "%s", i ? ",any" : "any");
        fcBufFmt(&args, ", %s", !*t ? "&g_targOpen" : TArgText(TokenCExpr(g, t, DollarAround, &around)));
    }
    return fcFmt(g->c, "typeArrayOfTArgAt(%s, fireTArgCompose(%s, %d%s), %s, %s, %d, %s)", v, TArgRef(g, fcFmt(g->c, "%s<%s>", head, fcBufDone(g->c, &anyText))), spec->typeArgs->count,
        fcBufDone(g->c, &args), open ? TArgOfExpr(g, "$array", 0, OwnerIn(g, v)) : "NULL", ArrClassC(g, ArrClassId(g, fcDtOfName(g->c, head))), fgAeFlags(elemCode), rest);
}
/* `&& typeArray(...)` for each level above the innermost arrays of a TypeArray of rank > 1: from the inside out, each an array of the arrays below it */
static const char* TypeArrayOuter(FgGen* g, const char* v, int elemCode, int rank, const char* demand) {
    FcBuf b = {0};
    const char* key;
    int level;
    fcBufStr(&b, "");
    if (rank < 2 || rank > 15) return "";
    key = fcFmt(g->c, "[%d]%s", elemCode & 0xBF, demand ? demand : "");
    for (level = rank - 1; level >= 1; level--) {
        int id = ArrClassId(g, key);
        fcBufFmt(&b, " && typeArray(%s, %d, %d, %s, %d, %s, 1)", v, AE_Class, level, ArrClassC(g, id), 16 | fgAeFlags(elemCode & 0x80), Constant(g, fcMakeString(g->c, ArrClassDisplay(g, key))));
        key = fcFmt(g->c, "[%d]%s", AE_Class | (elemCode & 0x80), key);
    }
    return fcBufDone(g->c, &b);
}
static const char* TypeArrayUnitArgs(FgGen* g, const FcChunk* chunk, int constIdx, int elemCode) { return TypeArrayUnitArgsOf(g, constIdx == 0xFFFF ? NULL : fgConstStr(chunk, constIdx), elemCode); }

/* what an element of a defined array of a class starts with */
static const FcConst* fgArrayClassZero(FgGen* g, const char* text) {
    const char* at = strchr(text, '\x02');
    if (at) {
        const FcEnumType* et = NULL;
        int i;
        for (i = 0; i < g->program->program->enums->count; i++) if (streq0(((const FcEnumType*)g->program->program->enums->items[i])->key, at + 1)) { et = (const FcEnumType*)g->program->program->enums->items[i]; break; }
        if (et && et->names->count > 0) return fcMakeEnum(g->c, *(int64_t*)et->values->items[0], et);
    }
    if (text[0] == '[') return fcMakeUndefined(g->c);   /* (an array of arrays) */
    return streq0(fgSpecSingleName(FG_SPEC(fgAeClassText(g->c, text))), "string") ? fcMakeString(g->c, "") : fcMakeUndefined(g->c);
}

/* The arrays of a class, a string or an enum by their DeclaredType text: the 1-based index of each in g_arrClasses. */
static int ArrClassId(FgGen* g, const char* text) {
    void* v;
    int id, a, i;
    FgSpec* spec;
    if (fcDictTry(g->arrClasses, text, &v)) return FC_VALI(v);
    fgNewEntry(g, FGT_Arrays, text);
    id = fcDictCount(g->arrClasses) + 1;
    if (fgArrKeyIsArray(text)) {
        /* (the entries of its element arrays first: they are in the table before it) */
        int code = fgArrKeyCode(text);
        if ((code & 0x3F) != AE_U8 && (code & 0x3F) != AE_Word) TypeArrayUnitArgsOf(g, fgArrKeyRest(text), code & 0xBF);
        id = fcDictCount(g->arrClasses) + 1;
        fcDictPut(g->arrClasses, fcStr(g->c, text), FC_IVAL(id));
        Constant(g, fcMakeUndefined(g->c));
        g->version++;
        return id;
    }
    fcDictPut(g->arrClasses, fcStr(g->c, text), FC_IVAL(id));
    spec = FG_SPEC(fgAeClassText(g->c, text));
    for (a = 0; a < spec->altCount; a++) for (i = 0; i < spec->alts[a].count; i++) HoldsExpr(g, "v", spec->alts[a].conds[i]);
    if (ArrClassTArgText(g, text)) TArgRef(g, ArrClassTArgText(g, text));
    Constant(g, fgArrayClassZero(g, text));
    g->version++;
    return id;
}

/* The names of the types a class is as a NULL-terminated table `name` written to `sb`; "NULL" for what is no class of the program. */
static const char* IsANames(FgGen* g, const char* cls, const char* name, FcBuf* sb) {
    FcRtClass* rc = fgClassOf(g, cls);
    FcDict* names;
    FcList* sorted;
    FcList* cs;
    const FcRtClass* r;
    int i;
    if (!rc) {   /* (an interface that extends others: itself and those - an IB is an IA when `interface IB : IA`, TYPING 2) */
        if (!cls || fgIfaceBases(g, cls)->count == 0) return "NULL";
        names = fcDictNew(g->c, FC_KEY_STR);
        fgIfaceClosure(g, cls, names, 0);
        sorted = fgSortedKeys(g->c, names, true);
        cs = fcListNew(g->c);
        for (i = 0; i < sorted->count; i++) fcListAdd(g->c, cs, (void*)CString(g, (const char*)sorted->items[i]));
        fcBufFmt(sb, "static const char* const %s[] = {%s, NULL};\n", name, fgJoin(g->c, cs, ", "));
        return name;
    }
    names = fcDictNew(g->c, FC_KEY_STR);
    for (r = rc; r; r = r->base) {
        fcSetAdd(names, fcPlainName(g->c, r->name));
        for (i = 0; i < r->interfaces->count; i++) fcSetAdd(names, fcPlainName(g->c, (const char*)r->interfaces->items[i]));
    }
    sorted = fgSortedKeys(g->c, names, true);
    cs = fcListNew(g->c);
    for (i = 0; i < sorted->count; i++) fcListAdd(g->c, cs, (void*)CString(g, (const char*)sorted->items[i]));
    fcBufFmt(sb, "static const char* const %s[] = {%s, NULL};\n", name, fgJoin(g->c, cs, ", "));
    return name;
}

/* The `is of` test of a program of one piece (`isof_Name`). */
static const char* IsOfFunction(FgGen* g, const char* typeName) {
    FcBuf sb = {0};
    FcList* ids = fcListNew(g->c);
    int i, enumIndex;
    for (i = 0; i < g->classList->count; i++) { FgClassInfo* c = (FgClassInfo*)g->classList->items[i]; if (ClassIs(c->rc, typeName)) fcListAdd(g->c, ids, FC_IVAL(c->id)); }
    fcBufFmt(&sb, "FIRE_MAYBE_UNUSED %sbool isof_%s(Value v) {\n", HelperStorage, Mangle(g, typeName));
    if ((enumIndex = EnumIndexNamed(g, typeName)) > 0) fcBufFmt(&sb, "    if (v.kind == K_Int) return v.reserved == %d;   // (the enum %s)\n", enumIndex, typeName);
    if (fgIsEnumView(g, typeName)) fcBufStr(&sb, "    if (v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) return true;   /* (TYPING 4.8) */\n");
    fcBufStr(&sb, "    if (v.kind != K_Class) return false;\n");
    fcBufStr(&sb, "    if (FIRE_UNLIKELY(!leafAlive(v))) return false;   /* (destroyed: its class is not known any more - `is of` and `!` throw before) */\n");
    if (ids->count == 0) fcBufStr(&sb, "    return false;\n");
    else {
        fcBufStr(&sb, "    switch (asObj(v)->cls) { ");
        for (i = 0; i < ids->count; i++) fcBufFmt(&sb, "case %d: ", FC_VALI(ids->items[i]));
        fcBufStr(&sb, "return true; default: return false; }\n");
    }
    fcBufStr(&sb, "}\n");
    return fcBufDone(g->c, &sb);
}

/* g_arrClasses: for each array of a class what fits, its name and what a defined one starts with. */
static const char* ArrClassTable(FgGen* g) {
    FcBuf sb = {0};
    FcList* byId;
    FcList* isA;
    FcList* rows;
    int i, a, k;
    if (fcDictCount(g->arrClasses) == 0) return "";
    fcBufStr(&sb, "");
    FC_DICT_EACH(g->arrClasses, e) {
        FgSpec* spec;
        if (fgArrKeyIsArray((const char*)e->key)) continue;
        spec = FG_SPEC(fgAeClassText(g->c, (const char*)e->key));
        for (a = 0; a < spec->altCount; a++) for (k = 0; k < spec->alts[a].count; k++) HoldsExpr(g, "v", spec->alts[a].conds[k]);
    }
    if (g->isOfWritten) {
        FcList* types = fgSortedKeys(g->c, g->isOfTypes, false);
        for (i = 0; i < types->count; i++) {
            const char* typeName = (const char*)types->items[i];
            if (fcDictHas(g->isOfWritten, typeName)) continue;
            fcBufStr(&sb, Modular ? ModIsOf(g, typeName) : IsOfFunction(g, typeName));
            fcSetAdd(g->isOfWritten, typeName);
        }
    }
    fgTableWritten(g, FGT_Arrays);
    byId = fgByValue(g, g->arrClasses);
    for (i = 0; i < byId->count; i++) {
        FcDictEntry* e = (FcDictEntry*)byId->items[i];
        FgSpec* spec;
        FcBuf fits = {0};
        int id = FC_VALI(e->value);
        if (fgArrKeyIsArray((const char*)e->key)) {
            int full = fgArrKeyCode((const char*)e->key), code = full & 0x3F;
            if (code == AE_U8 || code == AE_Word) fcBufFmt(&sb, "static bool %sacf_%d(Value v) { return arrBufFits(v, %s); }\n", Px, id, code == AE_Word ? "true" : "false");
            else fcBufFmt(&sb, "static bool %sacf_%d(Value v) { return arrOfFits(v, %d, %s); }\n", Px, id, code, TypeArrayUnitArgsOf(g, fgArrKeyRest((const char*)e->key), full & 0xBF));
            fcBufFmt(&sb, "static Value %sacz_%d(void) { return %s; }\n", Px, id, Constant(g, fcMakeUndefined(g->c)));
            continue;
        }
        spec = FG_SPEC(fgAeClassText(g->c, (const char*)e->key));
        if (ArrClassTArgText(g, (const char*)e->key)) fcBufFmt(&fits, "objFitsTArgs(v, %s) && (", TArgRef(g, ArrClassTArgText(g, (const char*)e->key)));
        if (spec->altCount == 0) fcBufStr(&fits, "true");
        for (a = 0; a < spec->altCount; a++) {
            if (a) fcBufStr(&fits, " || ");
            fcBufChar(&fits, '(');
            for (k = 0; k < spec->alts[a].count; k++) { if (k) fcBufStr(&fits, " && "); fcBufStr(&fits, HoldsExpr(g, "v", spec->alts[a].conds[k])); }
            fcBufChar(&fits, ')');
        }
        if (ArrClassTArgText(g, (const char*)e->key)) fcBufChar(&fits, ')');
        fcBufFmt(&sb, "static bool %sacf_%d(Value v) { return %s; }\n", Px, id, fcBufDone(g->c, &fits));
        fcBufFmt(&sb, "static Value %sacz_%d(void) { return %s; }\n", Px, id, Constant(g, fgArrayClassZero(g, (const char*)e->key)));
    }
    isA = fcListNew(g->c);
    for (i = 0; i < byId->count; i++) {
        FcDictEntry* e = (FcDictEntry*)byId->items[i];
        const char* single = fgArrKeyIsArray((const char*)e->key) ? NULL : fgSpecSingleName(FG_SPEC(fgAeClassText(g->c, (const char*)e->key)));
        fcListAdd(g->c, isA, (void*)IsANames(g, single ? single : "", fcFmt(g->c, "%saci_%d", Px, FC_VALI(e->value)), &sb));
    }
    rows = fcListNew(g->c);
    for (i = 0; i < byId->count; i++) {
        FcDictEntry* e = (FcDictEntry*)byId->items[i];
        int id = FC_VALI(e->value);
        const char* elem = Modular ? ArrKeyTArgText(g, (const char*)e->key) : NULL;
        fcListAdd(g->c, rows, (void*)fcFmt(g->c, "{%sacf_%d, %s, %sacz_%d, %s, NULL, %s}", Px, id, CString(g, ArrClassDisplay(g, (const char*)e->key)), Px, id, (const char*)isA->items[i], elem && *elem ? TArgRef(g, elem) : "NULL"));
    }
    fcBufFmt(&sb, "static const ArrClass %skArrClasses[] = {%s};\n", Px, fgJoin(g->c, rows, ", "));
    return fcBufDone(g->c, &sb);
}

/* CheckUnit on a Value variable as a statement: adaptSlot in place; NULL for a demand without a unit (`: any`), which AdaptUnitCall writes. */
static const char* AdaptUnitStmt(FgGen* g, const char* v, const char* demand, const char* exit) {
    bool toFloat = demand[0] == '#';
    const char* unit = fgTrimStart(demand, '#');
    const char* text;
    const char* call;
    int flags;
    if (streq0(unit, "any")) return NULL;
    text = StringConstant(g, UnitDemandDisplay(g, unit));
    flags = (fcStartsWith(unit, "any ") ? 1 : 0) | (toFloat ? 2 : 0);
    call = fcFmt(g->c, "adaptSlot(&%s, %s, %d, %s)", v, UnitC(g, UnitId(g, DemandUnit(g, unit))), flags, text);
    return exit ? fcFmt(g->c, "if (%s) %s", call, StubGoto(g, exit)) : fcFmt(g->c, "(void)%s;", call);
}
static bool fgIsIdentifier(const char* s) {
    const char* p;
    if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || *s == '_')) return false;
    for (p = s + 1; *p; p++) if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) return false;
    return true;
}
static const char* AdaptUnitCall(FgGen* g, const char* value, const char* demand) {
    bool toFloat = demand[0] == '#';
    const char* unit = fgTrimStart(demand, '#');
    bool dimensionOnly;
    const char* unitC;
    const char* call;
    if (streq0(unit, "any")) return toFloat ? fcFmt(g->c, "intToFloat(%s)", value) : value;
    dimensionOnly = fcStartsWith(unit, "any ");
    unitC = UnitC(g, UnitId(g, DemandUnit(g, unit)));
    call = fcFmt(g->c, "adaptUnit(%s, %s, %s, %s, %s)", value, unitC, dimensionOnly ? "true" : "false", toFloat ? "true" : "false", Constant(g, fcMakeString(g->c, UnitDemandDisplay(g, unit))));
    if (dimensionOnly || !fgIsIdentifier(value)) return call;
    return fcFmt(g->c, "(FIRE_LIKELY(%s.unit == %s && (%s.kind == K_Float%s)) ? %s : %s)", value, unitC, value, toFloat ? "" : fcFmt(g->c, " || %s.kind == K_Int", value), value, call);
}

/* ---- the dispatchers of interfaces ---- */
typedef struct FgIDisp { const char* iface; const char* name; int argc; } FgIDisp;
typedef struct FgImpl { FgClassInfo* cls; FcProto* proto; } FgImpl;
static const char* InterfaceDispatcherName(FgGen* g, const char* iface, const char* name, int argc) { return fcFmt(g->c, "icall_%s_%s_%d", Mangle(g, iface), Mangle(g, name), argc); }
static void fgAddIDispatch(FgGen* g, const char* iface, const char* name, int argc) {
    const char* key = fcFmt(g->c, "%s\x01%s\x01%d", iface, name, argc);
    FgIDisp* x;
    if (fcDictHas(g->interfaceDispatchers, key)) return;
    fgPermIn(g);
    x = (FgIDisp*)fcAlloc(g->c, sizeof *x);
    x->iface = fcStr(g->c, iface); x->name = fcStr(g->c, name); x->argc = argc;
    fcDictPut(g->interfaceDispatchers, key, x);
    fgPermOut(g);
}
/* SortedSet<(string Interface, string Name, int Argc)>: the default comparer of the strings (culture), then the count */
static int fgIDispCmp(const FgIDisp* a, const FgIDisp* b) {
    int r = fgCultureCmp(a->iface, b->iface);
    if (r) return r;
    if ((r = fgCultureCmp(a->name, b->name)) != 0) return r;
    return a->argc < b->argc ? -1 : a->argc > b->argc;
}
static FcList* fgSortedIDispatch(FgGen* g) {
    FcList* l = fcListNew(g->c);
    int i, k;
    FC_DICT_EACH(g->interfaceDispatchers, e) fcListAdd(g->c, l, e->value);
    for (i = 1; i < l->count; i++)
        for (k = i; k > 0 && fgIDispCmp((FgIDisp*)l->items[k - 1], (FgIDisp*)l->items[k]) > 0; k--) { void* t = l->items[k]; l->items[k] = l->items[k - 1]; l->items[k - 1] = t; }
    return l;
}
/* The classes of the program that implement the interface, each with its method `name(argc)` - when every one has exactly one, public, not static and
 * without default values; NULL otherwise. */
static FcList* InterfaceImplementations(FgGen* g, const char* iface, const char* name, int argc) {
    FcList* r = fcListNew(g->c);
    int i;
    for (i = 0; i < g->classList->count; i++) {
        FgClassInfo* c = (FgClassInfo*)g->classList->items[i];
        FgFound found;
        FgImpl* t;
        if (!ClassIs(c->rc, iface)) continue;
        if (FG_OVERLOADED(c->rc, name, argc)) return NULL;
        found = FG_FIND(c->rc, name, argc);
        if (!found.proto || found.proto->isStatic || found.access != ACC_Public || found.proto->paramCount != argc) return NULL;
        t = (FgImpl*)fcAlloc(g->c, sizeof *t);
        t->cls = c; t->proto = found.proto;
        fcListAdd(g->c, r, t);
    }
    return r->count > 0 ? r : NULL;
}
static bool DispatchNeedsList(FgGen* g, const char* name, int argc);
static bool InterfaceDispatchWorthwhile(FgGen* g, const char* iface, const char* name, int argc) {
    int i;
    if (LibraryRole || g->openWorld || DispatchNeedsList(g, name, argc) || ExtensionMethods(g, name, argc)->count > 0 || !InterfaceImplementations(g, iface, name, argc)) return false;
    if (RestrictedMethodName(g, name)) return true;
    for (i = 0; i < g->classList->count; i++) {
        FgClassInfo* c = (FgClassInfo*)g->classList->items[i];
        if (!ClassIs(c->rc, iface) && FG_FIND(c->rc, name, argc).proto) return true;
    }
    return false;
}
