/* native/forge/bytecode.c - what the bytecode compiler builds: the opcodes (native/tables/opcodes.def), chunks and their constants, functions, the
 * templates of handlers, the meta data of classes and of enums, extern signatures, the declared types (the texts the compiler writes) and the indexes of the
 * natives. Lists and dictionaries keep the order of insertion (dict.c); everything lives in the arena of the context. */

typedef enum FcOp {
#define FIRE_OP(name, number, operands, feature) OP_##name = number,
#include "../tables/opcodes.def"
#undef FIRE_OP
    OP__COUNT
} FcOp;

/* ---- the feature levels (native/tables/features.def): FC_LEVEL_<name> is the level of a feature; the level of each opcode (an opcode whose line in
 * opcodes.def names no feature of the table does not compile); fcFeatureMax: the highest level this forge knows - and writes at most ---- */
enum {
#define FIRE_FEATURE(name, level, text) FC_LEVEL_##name = level,
#include "../tables/features.def"
#undef FIRE_FEATURE
    FC_LEVEL__END
};
static const uint16_t fcOpLevel[OP__COUNT] = {
#define FIRE_OP(name, number, operands, feature) [number] = FC_LEVEL_##feature,
#include "../tables/opcodes.def"
#undef FIRE_OP
};
static const uint16_t fcFeatureLevels[] = {
#define FIRE_FEATURE(name, level, text) level,
#include "../tables/features.def"
#undef FIRE_FEATURE
};
static int fcFeatureMax(void) {
    int m = 1;
    size_t i;
    for (i = 0; i < sizeof fcFeatureLevels / sizeof fcFeatureLevels[0]; i++) if (fcFeatureLevels[i] > m) m = fcFeatureLevels[i];
    return m;
}
/* the flag bits of the program file the table knows, and the level of each (its feature) */
static const uint32_t fcFileFlagsKnown = 0
#define FIRE_FEATURE_FLAG(bit, name, feature) | (1u << (bit))
#include "../tables/features.def"
#undef FIRE_FEATURE_FLAG
    ;
static int fcFileFlagLevel(int bit) {
    switch (bit) {
#define FIRE_FEATURE_FLAG(bit, name, feature) case bit: return FC_LEVEL_##feature;
#include "../tables/features.def"
#undef FIRE_FEATURE_FLAG
        default: return 0;
    }
}
/* the level of a native (by name) and of a method id of a runtime call (`__MathCall(id, ...)`; id -1: not a constant): 0 - of level 1, nothing to tag */
static int fcNativeLevel(const char* name, int64_t id) {
    (void)id;
    if (!name) return 0;
#define FIRE_FEATURE_NATIVE(native, feature) if (strcmp(name, #native) == 0) return FC_LEVEL_##feature;
#define FIRE_FEATURE_CALL(native, num, feature) if (id == (num) && strcmp(name, #native) == 0) return FC_LEVEL_##feature;
#include "../tables/features.def"
#undef FIRE_FEATURE_CALL
#undef FIRE_FEATURE_NATIVE
    return 0;
}




/* ---- enum types: interned by their key ---- */
typedef struct FcEnumType { const char* name; bool isFlags; FcList* names; FcList* values; const char* key; } FcEnumType;   /* values: int64_t* */

static const char* fcEnumKeyOf(FcCtx* c, const char* name, bool isFlags, FcList* names, FcList* values) {
    FcBuf b = {0};
    int i;
    if (isFlags) fcBufStr(&b, "flag ");
    fcBufStr(&b, name);
    fcBufChar(&b, '{');
    for (i = 0; i < names->count; i++) {
        if (i) fcBufChar(&b, ',');
        fcBufFmt(&b, "%s=%" PRId64, (const char*)names->items[i], *(int64_t*)values->items[i]);
    }
    fcBufChar(&b, '}');
    return fcBufDone(c, &b);
}

/* ---- a constant of a chunk (a Value: undefined, bool, int, float, char, string, word) ---- */
enum { CK_Undefined = 0, CK_Bool = 1, CK_Int = 2, CK_Float = 3, CK_Char = 4, CK_String = 5, CK_Word = 6 };   /* the tags of the file */
typedef struct FcConst {
    int kind;
    int64_t i;              /* int, bool, char (a UTF-16 unit) */
    double f;
    uint64_t w;
    const char* s;          /* string (fc8) */
    const FcU* unit;        /* int, float, undefined: never NULL (Unit.Unitless) */
    const FcEnumType* en;   /* an int of an enum */
    int width;              /* NumericWidth: 8, 16, 32, 64 */
    int wide;               /* 0, 32, 64 */
} FcConst;

static FcConst* fcConstNew(FcCtx* c, int kind) {
    FcConst* v = (FcConst*)fcAlloc(c, sizeof *v);
    v->kind = kind;
    v->width = 64;
    if (kind == CK_Int || kind == CK_Float || kind == CK_Undefined) v->unit = FC_UNITLESS;
    return v;
}
static FcConst* fcMakeUndefined(FcCtx* c) { return fcConstNew(c, CK_Undefined); }
static FcConst* fcMakeInt(FcCtx* c, int64_t v) { FcConst* k = fcConstNew(c, CK_Int); k->i = v; return k; }
static FcConst* fcMakeIntU(FcCtx* c, int64_t v, const FcU* unit) { FcConst* k = fcMakeInt(c, v); if (unit) k->unit = unit; return k; }
static FcConst* fcMakeFloatU(FcCtx* c, double v, const FcU* unit) { FcConst* k = fcConstNew(c, CK_Float); k->f = v; if (unit) k->unit = unit; return k; }
static FcConst* fcMakeBool(FcCtx* c, bool v) { FcConst* k = fcConstNew(c, CK_Bool); k->i = v ? 1 : 0; return k; }
static FcConst* fcMakeString(FcCtx* c, const char* s) { FcConst* k = fcConstNew(c, CK_String); k->s = s; return k; }
static FcConst* fcMakeChar(FcCtx* c, uint16_t ch) { FcConst* k = fcConstNew(c, CK_Char); k->i = ch; return k; }
static FcConst* fcMakeWord(FcCtx* c, uint64_t w) { FcConst* k = fcConstNew(c, CK_Word); k->w = w; return k; }
static FcConst* fcMakeEnum(FcCtx* c, int64_t v, const FcEnumType* type) { FcConst* k = fcMakeInt(c, v); k->en = type; return k; }
/* Value.WithWide */
static FcConst* fcConstWithWide(FcCtx* c, const FcConst* v, int wide) {
    FcConst* k;
    if (v->kind != CK_Int) return (FcConst*)v;
    k = (FcConst*)fcAlloc(c, sizeof *k);
    *k = *v;
    k->wide = wide;
    return k;
}

/* the value of a literal of the tree (LiteralExpr.Value) */
static const FcU* fcUParse(FcCtx* c, const char* symbol);
static FcConst* fcConstOfValue(FcCtx* c, const FcValue* v) {
    switch (v->kind) {
        case VK_Bool: return fcMakeBool(c, v->b);
        case VK_Int: return fcMakeIntU(c, v->i, v->unitv ? v->unitv : (v->unit ? fcUParse(c, v->unit) : NULL));
        case VK_Float: return fcMakeFloatU(c, v->f, v->unitv ? v->unitv : (v->unit ? fcUParse(c, v->unit) : NULL));
        case VK_Char: { const unsigned char* p = (const unsigned char*)v->s; return fcMakeChar(c, p && *p ? fc8Next(&p) : (uint16_t)v->i); }
        case VK_String: return fcMakeString(c, v->s);
        default: { FcConst* k = fcMakeUndefined(c); if (v->unitv) k->unit = v->unitv; else if (v->unit) k->unit = fcUParse(c, v->unit); return k; }
    }
}

/* ---- HandlerTemplate ---- */
typedef struct FcHandler { FcList* catchTypes; FcList* catchAddrs; int finallyAddr; } FcHandler;   /* catchTypes: fc8 or NULL; catchAddrs: int; finallyAddr: -1 none */

/* ---- Chunk ---- */
typedef struct FcLineEntry { int offset, source, line; } FcLineEntry;
typedef struct FcLocalName { int depth, slot; const char* name; } FcLocalName;
typedef struct FcRtClass FcRtClass;
typedef struct FcProto FcProto;
/* the value on top of the stack at the address `at` - once the code before it has run - is what `note` says */
typedef struct FcTypeAt { int at; const FcTypeNote* note; } FcTypeAt;
/* The places a `resume` goes on at, in a program that has one (SPEC 7.5): the operations that end at an address in (from, to]. The first entry that fits counts, an
 * operation without one goes on behind itself. kind:
 * RP_Skip:  the statement is over - `pops` operands are left on the stack (those of the loops and `finally` blocks around it; counted from the frame, a catch block
 *           is one), the constant `index` goes on top (RP_Undef: `undefined`, RP_None: nothing does), and the program goes on at the address `slot`;
 * RP_Value: a `throw` as an expression, an element of a `foreach`, the check of a parameter - `pops` operands are gone and the constant `index` is the value;
 * RP_Local: the check of a parameter - the local `slot` gets the constant;
 * RP_Again: the place needs a value and its type has none - the same exception is thrown once more, that one cannot be resumed;
 * RP_Leave: a check of what a setter gets - it does not run, the assignment that called it has failed: its place is the one that counts, in the code around;
 * RP_Past:  only in the program files of level 18 - a check of an assignment, or its store: the program went on at `slot`, behind the assignment.
 * In a program file they stand behind the code (ResumeAt): nothing runs them. */
enum { RP_Value = 0, RP_Local = 1, RP_Past = 2, RP_Again = 3, RP_Leave = 4, RP_Skip = 5, RP_End = 0xFF };
#define RP_None 0xFFFF
#define RP_Undef 0xFFFE
#define RP_Foreach 0xFE   /* the pops of a ForeachItem: the loop goes on with the next element */
typedef struct FcResumeAt { int from, to, kind, pops, index, slot; } FcResumeAt;
typedef struct FcChunk {
    uint8_t* code;
    int len, cap;
    FcList* constants;      /* FcConst* */
    FcList* units;          /* const FcU* */
    FcList* functions;      /* FcProto* */
    FcList* receiverOffsets; FcList* receiverTexts;   /* ReceiverTypeArgs (NULL: none) */
    FcList* handlers;       /* FcHandler* */
    FcLineEntry* lines;
    int lineCount, lineCap;
    int lastMarkedSource, lastMarkedLine;
    FcLocalName* names;     /* DebugLocalNames in the order of their keys */
    int nameCount, nameCap;
    FcDict* nameIndex;      /* "depth,slot" -> index + 1 */
    int lastOpStart, lastHere;
    FcRtClass* ownerClass;
    FcTypeAt* typeNotes;   /* the static types of values (NoteType, compiler2.c), by their address: only for the native generator, never written into a program file */
    int typeNoteCount, typeNoteCap;
    FcList* resumePlaces;   /* FcResumeAt* (NULL: none) */
    int featureLevel;       /* the highest feature level of what was emitted into it (features.def; fcChunkOp, fcChunkUseFeature); 0: nothing */
} FcChunk;

static FcChunk* fcChunkNew(FcCtx* c) {
    FcChunk* k = (FcChunk*)fcAlloc(c, sizeof *k);
    k->constants = fcListNew(c);
    k->units = fcListNew(c);
    k->functions = fcListNew(c);
    k->handlers = fcListNew(c);
    k->lastMarkedSource = -1;
    k->lastMarkedLine = -1;
    k->lastOpStart = -1;
    k->lastHere = -1;
    k->nameIndex = fcDictNew(c, FC_KEY_STR);
    return k;
}
static void fcChunkByte(FcCtx* c, FcChunk* k, int b) {
    if (k->len == k->cap) {
        int ncap = k->cap ? k->cap * 2 : 64;
        uint8_t* n = (uint8_t*)fcAlloc(c, (size_t)ncap);
        if (k->len) memcpy(n, k->code, (size_t)k->len);
        k->code = n;
        k->cap = ncap;
    }
    k->code[k->len++] = (uint8_t)b;
}
static int fcLineOrigin(const FcCtx* c, int source, int line, int* src, const char** file);
/* (the line of the source's file - or of a file `#include`d into it, as a source of its own: preprocessor.c FcLineMap) */
static void fcChunkMarkLine(FcCtx* c, FcChunk* k, int source, int line) {
    line = fcLineOrigin(c, source, line, &source, NULL);
    if (source == k->lastMarkedSource && line == k->lastMarkedLine) return;
    if (k->lineCount == k->lineCap) {
        int ncap = k->lineCap ? k->lineCap * 2 : 16;
        FcLineEntry* n = (FcLineEntry*)fcAlloc(c, sizeof(FcLineEntry) * (size_t)ncap);
        if (k->lineCount) memcpy(n, k->lines, sizeof(FcLineEntry) * (size_t)k->lineCount);
        k->lines = n;
        k->lineCap = ncap;
    }
    k->lines[k->lineCount].offset = k->len;
    k->lines[k->lineCount].source = source;
    k->lines[k->lineCount].line = line;
    k->lineCount++;
    k->lastMarkedSource = source;
    k->lastMarkedLine = line;
}
/* DebugLocalNames[(depth, slot)] = name */
static void fcChunkMarkLocalName(FcCtx* c, FcChunk* k, int depth, int slot, const char* name) {
    const char* key = fcFmt(c, "%d,%d", depth, slot);
    void* at;
    if (fcDictTry(k->nameIndex, key, &at)) { k->names[FC_VALI(at) - 1].name = name; return; }
    if (k->nameCount == k->nameCap) {
        int ncap = k->nameCap ? k->nameCap * 2 : 8;
        FcLocalName* n = (FcLocalName*)fcAlloc(c, sizeof(FcLocalName) * (size_t)ncap);
        if (k->nameCount) memcpy(n, k->names, sizeof(FcLocalName) * (size_t)k->nameCount);
        k->names = n;
        k->nameCap = ncap;
    }
    k->names[k->nameCount].depth = depth;
    k->names[k->nameCount].slot = slot;
    k->names[k->nameCount].name = name;
    k->nameCount++;
    fcDictPut(k->nameIndex, key, FC_IVAL(k->nameCount));
}
/* (the code only grows: the addresses come in order; of two expressions that end at the same address the outer one counts) */
static void fcChunkNoteType(FcCtx* c, FcChunk* k, const FcTypeNote* note) {
    if (k->typeNoteCount > 0 && k->typeNotes[k->typeNoteCount - 1].at == k->len) { k->typeNotes[k->typeNoteCount - 1].note = note; return; }
    if (k->typeNoteCount == k->typeNoteCap) {
        int ncap = k->typeNoteCap ? k->typeNoteCap * 2 : 16;
        FcTypeAt* n = (FcTypeAt*)fcAlloc(c, sizeof(FcTypeAt) * (size_t)ncap);
        if (k->typeNoteCount) memcpy(n, k->typeNotes, sizeof(FcTypeAt) * (size_t)k->typeNoteCount);
        k->typeNotes = n;
        k->typeNoteCap = ncap;
    }
    k->typeNotes[k->typeNoteCount].at = k->len;
    k->typeNotes[k->typeNoteCount++].note = note;
}
/* the static type of the value on top of the stack at `at`, NULL: nothing is known */
static const FcTypeNote* fcChunkTypeAt(const FcChunk* k, int at) {
    int lo = 0, hi = k->typeNoteCount - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (k->typeNotes[mid].at == at) return k->typeNotes[mid].note;
        if (k->typeNotes[mid].at < at) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}
static void fcChunkUseFeature(FcChunk* k, int level);
static FcResumeAt* fcChunkResumePlace(FcCtx* c, FcChunk* k, int from, int to, int kind, int pops, int index, int slot) {
    FcResumeAt* p;
    if (from >= to || to > 0xFFFF) return NULL;
    if (!k->resumePlaces) k->resumePlaces = fcListNew(c);
    p = (FcResumeAt*)fcAlloc(c, sizeof *p);
    p->from = from; p->to = to; p->kind = kind; p->pops = pops; p->index = index; p->slot = slot;
    fcListAdd(c, k->resumePlaces, p);
    fcChunkUseFeature(k, kind == RP_Skip ? FC_LEVEL_ResumeSkips : FC_LEVEL_Resumes);
    return p;
}
/* (the places from the address on: a whole of which they are parts has one of its own) */
static void fcChunkResumeDrop(FcChunk* k, int from) {
    while (k->resumePlaces && k->resumePlaces->count > 0 && ((const FcResumeAt*)k->resumePlaces->items[k->resumePlaces->count - 1])->from >= from) k->resumePlaces->count--;
}
static void fcChunkMarkDeclaredName(FcCtx* c, FcChunk* k, int offset, const char* name) { fcChunkMarkLocalName(c, k, -1, offset, name); }
static int fcChunkAddConstant(FcCtx* c, FcChunk* k, FcConst* v) { fcListAdd(c, k->constants, v); return k->constants->count - 1; }
static int fcChunkAddUnit(FcCtx* c, FcChunk* k, const FcU* u) { fcListAdd(c, k->units, (void*)u); return k->units->count - 1; }
static int fcChunkAddProto(FcCtx* c, FcChunk* k, FcProto* p) { fcListAdd(c, k->functions, p); return k->functions->count - 1; }
static int fcChunkAddHandler(FcCtx* c, FcChunk* k, FcHandler* h) { fcListAdd(c, k->handlers, h); return k->handlers->count - 1; }
static void fcChunkUseFeature(FcChunk* k, int level) { if (level > k->featureLevel) k->featureLevel = level; }
static void fcChunkOp(FcCtx* c, FcChunk* k, FcOp op) { k->lastOpStart = k->len; fcChunkByte(c, k, (int)op); fcChunkUseFeature(k, fcOpLevel[op]); }
static bool fcChunkEndsWithOp(const FcChunk* k, FcOp op, int operandBytes) {
    return k->lastOpStart >= 0 && k->lastOpStart == k->len - 1 - operandBytes && k->code[k->lastOpStart] == (uint8_t)op && k->lastHere != k->len;
}
static void fcChunkReplaceLastOp(FcChunk* k, FcOp op) { k->code[k->lastOpStart] = (uint8_t)op; fcChunkUseFeature(k, fcOpLevel[op]); }
static void fcChunkU16(FcCtx* c, FcChunk* k, int v) { fcChunkByte(c, k, v & 0xFF); fcChunkByte(c, k, (v >> 8) & 0xFF); }
static void fcChunkPatchU16(FcChunk* k, int at, int v) { k->code[at] = (uint8_t)(v & 0xFF); k->code[at + 1] = (uint8_t)((v >> 8) & 0xFF); }
/* The place of the operation that ends at `to`, NULL: none */
static const FcResumeAt* fcChunkResumeAt(const FcChunk* k, int to) {
    int i;
    for (i = 0; k->resumePlaces && i < k->resumePlaces->count; i++) {
        const FcResumeAt* p = (const FcResumeAt*)k->resumePlaces->items[i];
        if (p->from < to && to <= p->to) return p;
    }
    return NULL;
}
static int fcChunkHere(FcChunk* k) { k->lastHere = k->len; return k->len; }
/* ReceiverTypeArgs[offset] = text */
static void fcChunkReceiverTypeArgs(FcCtx* c, FcChunk* k, int offset, const char* text) {
    int i;
    if (!k->receiverOffsets) { k->receiverOffsets = fcListNew(c); k->receiverTexts = fcListNew(c); }
    for (i = 0; i < k->receiverOffsets->count; i++) if (FC_VALI(k->receiverOffsets->items[i]) == offset) { k->receiverTexts->items[i] = (void*)text; return; }
    fcListAdd(c, k->receiverOffsets, FC_IVAL(offset));
    fcListAdd(c, k->receiverTexts, (void*)text);
}

/* ---- FunctionProto ---- */
struct FcProto {
    FcChunk* chunk;
    int paramCount;
    FcList* paramDefaults;   /* FcProto* or NULL */
    int access;              /* AccessModifier, -1: null */
    bool isStatic;
    uint32_t refMask;
    FcList* selectorPath;    /* NULL: none */
    uint64_t captureCopyMask, captureMovedMask;
    FcList* paramTypes;      /* fc8 or NULL entries; NULL: none */
    FcList* paramSigs;       /* per parameter the full type behind its kind (SPEC 5.4.3): "" or "<signature>" or "<signature>\x08<run-time test>"; NULL: none.
                              * In the program file it follows the descriptor after \x07 (FullTypeOverloads). */
    const char* fieldGetterOf;
    FcList* paramNames;      /* NULL: none */
    int typeParamCount;
    bool readsOnly;
    FcList* specializations; /* NULL: none */
    const char* specOwner;
    FcList* specArgs;        /* NULL: none */
    int64_t specDefinedMask;
    uint8_t* specParamKinds;
    int specParamKindCount;  /* -1: none */
};
static FcProto* fcProtoNew(FcCtx* c, FcChunk* chunk, int paramCount, int access, FcList* paramDefaults, bool isStatic) {
    FcProto* p = (FcProto*)fcAlloc(c, sizeof *p);
    p->chunk = chunk;
    p->paramCount = paramCount;
    p->paramDefaults = paramDefaults ? paramDefaults : fcListNew(c);
    p->access = access;
    p->isStatic = isStatic;
    p->specParamKindCount = -1;
    return p;
}

/* ---- ClassMeta ---- */
typedef struct FcAttributeMeta { const char* name; FcList* argTexts; const char* argsJson; } FcAttributeMeta;
typedef struct FcMemberMeta {
    const char* name; const char* kind; const char* typeName; const char* access;
    bool isStatic, isReadonly, canRead, canWrite;
    const char* unit;
    FcList* paramNames; FcList* paramTypes; FcList* attributes;
} FcMemberMeta;
typedef struct FcClassMeta { FcList* members; FcList* baseNames; FcList* attributes; FcList* declaredInterfaces; } FcClassMeta;

static FcMemberMeta* fcMemberMetaNew(FcCtx* c) {
    FcMemberMeta* m = (FcMemberMeta*)fcAlloc(c, sizeof *m);
    m->name = ""; m->kind = "field"; m->typeName = ""; m->access = "public";
    m->canRead = m->canWrite = true;
    m->unit = "";
    m->paramNames = fcListNew(c); m->paramTypes = fcListNew(c); m->attributes = fcListNew(c);
    return m;
}

/* ---- RuntimeClass ---- */
typedef struct FcFieldInfo {
    const char* requiredUnit;
    int requiredKind;
    const char* requiredType;
    int requiredArray;
    const char* requiredArrayType;
    const char* arrayOfParam;
    bool derivedDefined;
    int access;
    bool isStatic;
    const char* typeText;
    FcList* attributes;      /* FcAttributeMeta*, NULL: none */
} FcFieldInfo;

struct FcRtClass {
    const char* name;
    FcClassDecl* decl;
    FcRtClass* base;
    bool isActor, isFrozen, isReflectionHelper, keep, notSerializable, noCopy;
    FcClassMeta* meta;
    FcList* interfaces;
    FcList* baseTypeArgs;    /* NULL: none */
    FcList* interfaceTypeArgs;   /* NULL: none; else one entry per `interfaces`: the texts of its type arguments (FcList*, `$k` a type parameter of the
                                  * class) or NULL (raw: every one `any`) - DECISIONS Nachtrag 19.12.2026 (3) */
    FcList* keptMembers;     /* NULL: none */
    FcList* fieldNames; FcList* fieldInits;
    FcDict* ownFieldInfo;    /* name -> FcFieldInfo* */
    FcList* staticFieldNames; FcList* staticFieldInits;
    FcDict* readonlyStatics; /* NULL: none */
    FcDict* methods;         /* name -> FcList* of FcProto* */
    FcList* ctorArities; FcList* ctorProtos;   /* Constructors */
    FcList* extraConstructors;
    FcProto* destructor;
    FcDict* thisReads;       /* name -> FcList* of fc8, NULL: none */
};

static FcRtClass* fcRtClassNew(FcCtx* c, const char* name, FcClassDecl* decl) {
    FcRtClass* rc = (FcRtClass*)fcAlloc(c, sizeof *rc);
    rc->name = name;
    rc->decl = decl;
    rc->interfaces = fcListNew(c);
    rc->fieldNames = fcListNew(c); rc->fieldInits = fcListNew(c);
    rc->ownFieldInfo = fcDictNew(c, FC_KEY_STR);
    rc->staticFieldNames = fcListNew(c); rc->staticFieldInits = fcListNew(c);
    rc->methods = fcDictNew(c, FC_KEY_STR);
    rc->ctorArities = fcListNew(c); rc->ctorProtos = fcListNew(c);
    rc->extraConstructors = fcListNew(c);
    return rc;
}
/* the type of a parameter for comparing signatures (the same number of parameters and the same types) */
static const char* fcOverloadTypeAt(const FcProto* p, int i) {
    const char* t = p->paramTypes && i < p->paramTypes->count ? (const char*)p->paramTypes->items[i] : NULL;
    return t ? t : "";
}
/* the full type of a parameter behind its kind: "<signature>" up to \x08, then the run-time test ("": none) */
static const char* fcOverloadSigAt(const FcProto* p, int i) {
    const char* t = p->paramSigs && i < p->paramSigs->count ? (const char*)p->paramSigs->items[i] : NULL;
    return t ? t : "";
}
static const char* fcOverloadOpAt(const FcProto* p, int i) {
    const char* op = strchr(fcOverloadSigAt(p, i), '\x08');
    return op ? op + 1 : "";
}
static bool fcSameSigKey(const char* a, const char* b) {
    for (; *a && *a != '\x08' && *a == *b; a++, b++) {}
    return (!*a || *a == '\x08') && (!*b || *b == '\x08');
}
static bool fcSigKeyOfParam(const char* sig) { for (; *sig && *sig != '\x08'; sig++) if (*sig == '$') return true; return false; }   /* (it names a type parameter) */
static bool fcSameOverloadType(const FcProto* a, const FcProto* b, int i) {
    return strcmp(fcOverloadTypeAt(a, i), fcOverloadTypeAt(b, i)) == 0 && fcSameSigKey(fcOverloadSigAt(a, i), fcOverloadSigAt(b, i));
}
/* (the descriptor as the program file and an exact hint have it: the kind, then \x07 and the signature) */
static const char* fcOverloadJoined(FcCtx* c, const char* kind, const char* sig) { return sig && *sig ? fcFmt(c, "%s\x07%s", kind ? kind : "", sig) : kind; }
static const char* fcSigKeyOnly(FcCtx* c, const char* sig) { const char* cut = sig ? strchr(sig, '\x08') : NULL; return cut ? fcFmt(c, "%.*s", (int)(cut - sig), sig) : sig; }
static bool fcSameSignature(const FcProto* a, const FcProto* b) {
    int i;
    if (a->paramCount != b->paramCount || a->typeParamCount != b->typeParamCount) return false;
    for (i = 0; i < a->paramCount; i++) if (!fcSameOverloadType(a, b, i)) return false;
    return true;
}
/* adds a method: a second one of the same name and number of parameters is an overload */
static void fcRtAddMethod(FcCtx* c, FcRtClass* rc, const char* name, FcProto* proto);
/* adds a constructor (more than one of a number of parameters: overloads) */
static void fcRtAddConstructor(FcCtx* c, FcRtClass* rc, FcProto* proto);

/* ---- ExternSignature ---- */
typedef struct FcExternSig {
    const char* libName;
    FcList* paramTypes;      /* FcTypeRef* (NULL entries) */
    FcTypeRef* returnType;
    const char* inlineC;
    FcList* paramNames;      /* NULL: none */
    int inlineSource, inlineLine;
    const char* displayName;
} FcExternSig;

/* ---- DeclaredType: the texts ---- */
#define DT_DisplayEnd "\x01"
#define DT_TypeParamEnd '\x03'
#define DT_NonNullMark '\x04'
#define DT_TypeArgsMark '\x05'
#define DT_TypeArgSep "\x06"
static const char* fcDtNonNullOf(FcCtx* c, const char* text) { return text[0] == DT_NonNullMark ? text : fcFmt(c, "\x04%s", text); }
#define DT_MayUndefMark '\x0e'
static const char* fcDtMayUndefOf(FcCtx* c, const char* text) { return fcFmt(c, "\x0e%s", text); }
static bool fcDtIsNonNull(const char* text) { return text && text[0] == DT_NonNullMark; }
static const char* fcDtWithTypeArgs(FcCtx* c, const char* text, FcList* typeArgs) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, text);
    fcBufChar(&b, DT_TypeArgsMark);
    for (i = 0; i < typeArgs->count; i++) { if (i) fcBufStr(&b, DT_TypeArgSep); fcBufStr(&b, (const char*)typeArgs->items[i]); }
    return fcBufDone(c, &b);
}
/* The text of a type argument with the type parameters in it (`$k`, `$k@Class`, `$k@`) replaced by `args[k]` (a text; NULL or "" or out of range: not known,
 * `any`) - `List<$0>` with "int" is "List<int>", with nothing "List<any>" (the raw form, as "List" is): every place that makes such a text (the compiler,
 * the VM, the runtime's fireTArgCompose) writes it the same. DECISIONS Nachtrag 19.12.2026 (3). */
/* `defined T`, `undefined T` with the text of what T stands for: "!int", "int![]" (the elements of an array); a type nothing is known of, one that has it already: itself */
static const char* fcTArgDefined(FcCtx* c, const char* t) {
    size_t n = strlen(t);
    if (!n || t[0] == '!' || !strcmp(t, "any")) return t;
    if (n > 2 && t[n - 1] == ']' && t[n - 2] == '[') return fcIsDefinableArrayText(t) ? fcFmt(c, "%.*s![]", (int)(n - 2), t) : t;
    return fcFmt(c, "!%s", t);
}
/* what `defined` stands before: "int" of "!int", "int[]" of "int![]"; NULL: `t` is no such type argument */
static const char* fcTArgDefinedOf(FcCtx* c, const char* t) {
    size_t n = strlen(t);
    if (t[0] == '!') return t + 1;
    return n > 3 && t[n - 1] == ']' && t[n - 2] == '[' && t[n - 3] == '!' ? fcFmt(c, "%.*s[]", (int)(n - 3), t) : NULL;
}
/* the arrays of what `t` is: "int[]" of "int"; of a `defined` type the plain one ("int[][]" of "int![]"); a type nothing is known of: itself */
static const char* fcTArgArray(FcCtx* c, const char* t) {
    const char* of = fcTArgDefinedOf(c, t);
    if (!t[0] || !strcmp(t, "any")) return t;
    if (of) t = of;
    return strchr(t, '$') ? fcFmt(c, "[%s", t) : fcFmt(c, "%s[]", t);
}
/* `frozen T[]` of the array type `t`: "int~[]" of "int[]" */
static const char* fcTArgFrozen(FcCtx* c, const char* t) {
    size_t n = strlen(t), e;
    if (t[0] == '[') return fcFmt(c, "~%s", t);
    if (!(n > 2 && t[n - 1] == ']' && t[n - 2] == '[') || fcIsFrozenArrText(t)) return t;
    e = fcArrTextElem(t);
    return fcFmt(c, "%.*s~%s", (int)e, t, t + e);
}
/* the head in the text of an array of rank > 1 of a type parameter, `T a[][]`: its one type argument is the type of its elements, `T[]` (ClassArrayCode) */
#define FC_ArraysOfParam "."
static const char* fcTArgBare(FcCtx* c, const char* t) { const char* of = fcTArgDefinedOf(c, t); return of ? of : t; }
static const char* fcTypeTextSubst(FcCtx* c, const char* text, FcList* args);
static const char* fcTypeTextSubstAt(FcCtx* c, const char** s, FcList* args, bool nested) {
    FcBuf b = {0};
    const char* p = *s;
    if (*p == '~' && p[1] == '[') { (*s)++; return fcTArgFrozen(c, fcTypeTextSubstAt(c, s, args, nested)); }   /* (`frozen Pair<T>[]`) */
    if (*p == '[') {   /* (`T[]`) */
        (*s)++;
        return fcTArgArray(c, fcTypeTextSubstAt(c, s, args, nested));
    }
    if ((*p == '!' || *p == '?') && (p[1] == '$' || p[1] == '[' || p[1] == '~')) {   /* (`defined T`, `undefined T`, `defined T[]`) */
        const char* t;
        (*s)++;
        t = fcTypeTextSubstAt(c, s, args, nested);
        return *p == '!' ? fcTArgDefined(c, t) : t[0] == '!' ? t + 1 : t[0] == '$' ? fcFmt(c, "?%s", t) : t;
    }
    fcBufStr(&b, "");
    if (*p == '$') {
        int k = atoi(p + 1);
        const char* a;
        for (p++; *p && *p != ',' && *p != '>' && *p != '<' && *p != '|'; p++) {}
        *s = p;
        a = args && k >= 0 && k < args->count ? (const char*)args->items[k] : NULL;
        fcBufFree(&b);
        return a && a[0] ? a : nested ? "any" : "";
    }
    while (*p && *p != ',' && *p != '>' && *p != '<' && *p != '|') fcBufChar(&b, *p++);
    if (*p == '<') {
        fcBufChar(&b, *p++);
        for (;;) {
            fcBufStr(&b, fcTypeTextSubstAt(c, &p, args, true));
            if (*p == ',') { fcBufChar(&b, ','); p++; continue; }
            if (*p == '>') p++;
            break;
        }
        fcBufChar(&b, '>');
    }
    *s = p;
    return fcBufDone(c, &b);
}
static const char* fcTypeTextSubst(FcCtx* c, const char* text, FcList* args) {
    const char* s = text;
    if (!text || !strchr(text, '$')) return text;
    return fcTypeTextSubstAt(c, &s, args, false);
}
static const char* fcDtWithoutTypeArgs(FcCtx* c, const char* text) { const char* at = strchr(text, DT_TypeArgsMark); return at ? fcStrN(c, text, (size_t)(at - text)) : text; }
static const char* fcDtOfName(FcCtx* c, const char* name) { return fcFmt(c, "%s" DT_DisplayEnd "%s", fcPlainName(c, name), name); }
/* A lambda type as a type argument: "lambda/<n>", and where its types are known "lambda/<n>/<the text of CheckLambdaTypes>" - the text in letters, digits
 * and `_XX` (the byte in hex), so that it stands in a type argument text as a name does (lamTArgDecode of the run time reads it back). */
static const char* fcLambdaTArgText(FcCtx* c, int paramCount, const char* types) {
    FcBuf b = {0};
    const unsigned char* s;
    if (!types || !*types || strchr(types, '$')) return fcFmt(c, "lambda/%d", paramCount);
    fcBufFmt(&b, "lambda/%d/", paramCount);
    for (s = (const unsigned char*)types; *s; s++) {
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9')) fcBufChar(&b, (char)*s);
        else fcBufFmt(&b, "_%02X", (unsigned)*s);
    }
    return fcBufDone(c, &b);
}
/* A lambda type with type parameters in it, `undefined lambda<T>` (feature level 12): "lambda/1/<its text with a place for each>" and behind it the type arguments
 * for them, `<$0@Box>` - the run time puts in what they stand for and has the text of `undefined lambda<Dog>` (lamTemplateFill) */
static const char* fcLambdaTArgTemplate(FcCtx* c, int paramCount, const char* types, FcList* places) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, fcLambdaTArgText(c, paramCount, types));
    for (i = 0; i < places->count; i++) fcBufFmt(&b, "%c%s", i ? ',' : '<', (const char*)places->items[i]);
    fcBufChar(&b, '>');
    return fcBufDone(c, &b);
}
/* (and back; NULL: the text carries no types) */
static const char* fcLambdaTArgTypes(FcCtx* c, const char* targ) {
    FcBuf b = {0};
    const char* s = targ && !strncmp(targ, "lambda/", 7) ? strchr(targ + 7, '/') : NULL;
    if (!s) return NULL;
    fcBufStr(&b, "");
    for (s++; *s; s++) {
        if (*s == '_' && s[1] && s[2]) {
            int hi = s[1] <= '9' ? s[1] - '0' : s[1] - 'A' + 10, lo = s[2] <= '9' ? s[2] - '0' : s[2] - 'A' + 10;
            fcBufChar(&b, (char)(hi * 16 + lo));
            s += 2;
        } else fcBufChar(&b, *s);
    }
    return fcBufDone(c, &b);
}
/* (the type as a program writes it, for a message and as the element type an array displays: "(int lambda<int,string>)" - `types`: the text of
 * CheckLambdaTypes; lamTypesDisplay of the run time writes the same) */
static const char* fcLambdaTypesDisplay(FcCtx* c, const char* types, int paramCount) {
    FcBuf b = {0};
    const char* res = strchr(types, '\x08');
    const char* d;
    int i;
    res = res ? strchr(res, '\x07') : NULL;
    fcBufFmt(&b, "(%s lambda<", res ? res + 1 : "any");
    for (i = 0, d = types; i < paramCount; i++) {
        const char* end = d;
        const char* sig;
        while (*end && *end != ';' && *end != '\x08') end++;
        sig = (const char*)memchr(d, '\x07', (size_t)(end - d));
        fcBufFmt(&b, "%s%s", i ? "," : "", sig ? fcStrN(c, sig + 1, (size_t)(end - sig - 1)) : "any");
        d = *end == ';' ? end + 1 : end;
    }
    fcBufStr(&b, ">)");
    {   /* (a generic class that shares its name with others, "Box`2": without the number) */
        const char* t = fcBufDone(c, &b);
        FcBuf plain = {0};
        if (!strchr(t, '`')) return t;
        while (*t) if (*t == '`') { for (t++; *t >= '0' && *t <= '9'; t++) {} } else fcBufChar(&plain, *t++);
        return fcBufDone(c, &plain);
    }
}
/* the DeclaredType of a lambda type from its type argument text ("lambda/2", "lambda/1/<types>"): what an array of lambdas checks its elements with */
static const char* fcDtOfLambdaTArg(FcCtx* c, const char* targ) {
    const char* types = fcLambdaTArgTypes(c, targ);
    int n = atoi(targ + 7);
    if (!types) return fcFmt(c, "lambda with %d parameter(s)" DT_DisplayEnd "lambda/%d", n, n);
    return fcFmt(c, "%s" DT_DisplayEnd "%s", fcLambdaTypesDisplay(c, types, n), targ);
}
/* What the run time can ask a value (`T (is of Animal)`): the outer name of a type - not an array, a lambda type or another type parameter (resolveName
 * gives NULL), which the type checker alone compares (CheckWhere). A group of which nothing is left would refuse or let through every value: then the
 * parameter has no conditions at run time. */
static bool fcTcAtRunTime(const FcTypeConstraint* tc, const char* (*resolveName)(void* self, const char* n), void* self) {
    if (tc->kind != TCK_IsOf) return true;
    if (tc->type && (tc->type->arrayRank > 0 || tc->type->pointerDepth > 0 || (tc->type->lambdaSignature && (tc->type->lambdaSignature->paramTypeNames->count > 0 || tc->type->lambdaSignature->returnTypeName || tc->type->lambdaSignature->returnType)))) return false;
    return resolveName(self, tc->name) != NULL;
}
static FcList* fcTpRunTimeGroups(FcCtx* c, const FcTypeParam* tp, const char* (*resolveName)(void* self, const char* n), void* self) {
    FcList* groups = fcListNew(c);
    int g, k;
    for (g = 0; g < tp->constraintGroups->count; g++) {
        FcList* all = ((FcTypeConstraintGroup*)tp->constraintGroups->items[g])->constraints;
        FcTypeConstraintGroup* kept = (FcTypeConstraintGroup*)fcAlloc(c, sizeof *kept);
        kept->constraints = fcListNew(c);
        for (k = 0; k < all->count; k++) if (fcTcAtRunTime((const FcTypeConstraint*)all->items[k], resolveName, self)) fcListAdd(c, kept->constraints, all->items[k]);
        if (kept->constraints->count == 0) return fcListNew(c);
        fcListAdd(c, groups, kept);
    }
    return groups;
}
/* the text of a declared type that is a type parameter */
static const char* fcDtOfTypeParam(FcCtx* c, FcTypeParam* tp, int index, const char* owner, const char* (*resolveName)(void* self, const char* n), void* self) {
    FcBuf b = {0};
    FcList* groups = fcTpRunTimeGroups(c, tp, resolveName, self);
    int g, k;
    fcBufStr(&b, tp->name);
    if (groups->count > 0) {
        fcBufStr(&b, " (");
        for (g = 0; g < groups->count; g++) {
            FcTypeConstraintGroup* grp = (FcTypeConstraintGroup*)groups->items[g];
            if (g) fcBufStr(&b, " or ");
            for (k = 0; k < grp->constraints->count; k++) {
                FcTypeConstraint* tc = (FcTypeConstraint*)grp->constraints->items[k];
                if (k) fcBufStr(&b, " and ");
                fcBufStr(&b, tc->kind == TCK_IsOf ? "is of " : "is in ");
                fcBufStr(&b, tc->name);
            }
        }
        fcBufChar(&b, ')');
    }
    fcBufFmt(&b, DT_DisplayEnd "@%d@%s", index, owner);
    fcBufChar(&b, DT_TypeParamEnd);
    for (g = 0; g < groups->count; g++) {
        FcTypeConstraintGroup* grp = (FcTypeConstraintGroup*)groups->items[g];
        if (g) fcBufChar(&b, '|');
        for (k = 0; k < grp->constraints->count; k++) {
            FcTypeConstraint* tc = (FcTypeConstraint*)grp->constraints->items[k];
            if (k) fcBufChar(&b, '&');
            if (tc->kind == TCK_IsOf) fcBufStr(&b, resolveName(self, tc->name));
            else { fcBufStr(&b, "in:"); fcBufStr(&b, tc->name); }
        }
    }
    return fcBufDone(c, &b);
}
/* The text of a type parameter read back: the index and the class of a type parameter (-1: none) */
static int fcDtTypeParamIndex(FcCtx* c, const char* text, const char** typeParamClass) {
    const char* t = text;
    const char* end;
    const char* rest;
    const char* tpEnd;
    const char* at;
    if (t[0] == DT_NonNullMark || t[0] == DT_MayUndefMark) t++;
    end = strchr(t, '\x01');
    if (!end) return -1;
    rest = end + 1;
    if (*rest != '@') return -1;
    tpEnd = strchr(rest, DT_TypeParamEnd);
    if (!tpEnd) return -1;
    at = strchr(rest + 1, '@');
    if (!at || at > tpEnd) return -1;
    if (typeParamClass) *typeParamClass = fcStrN(c, at + 1, (size_t)(tpEnd - at - 1));
    return atoi(rest + 1);
}

/* ---- DeclaredKind ---- */
#define DK_UnitlessBit 0x80
#define DK_KeepsWidthBit 0x40
#define DK_NonNullBit 0x20
#define DK_StringKind (TAG_String + 1)
static bool fcDkIsUnitlessLiteral(const FcExpr* e) {
    if (!e) return true;
    if (e->kind == EK_LiteralExpr) {
        const FcValue* v = &((const FcLiteralExpr*)e)->value;
        return (v->kind == VK_Int || v->kind == VK_Float) && (v->unitv ? fcUIsUnitless(v->unitv) : v->unit == NULL);
    }
    if (e->kind == EK_UnaryExpr) return fcDkIsUnitlessLiteral(((const FcUnaryExpr*)e)->operand);
    return false;
}
static int fcDkOf(const FcTypeRef* type, const FcExpr* initializer) {
    int unitless, nonNull;
    if (!type || type->pointerDepth != 0 || type->arrayRank != 0 || type->lambdaSignature != NULL) return 0;
    unitless = type->unit == NULL && fcDkIsUnitlessLiteral(initializer) ? DK_UnitlessBit : 0;
    nonNull = type->nonNull ? DK_NonNullBit : 0;
    if (streq0(type->baseName, "int")) return (TAG_Int + 1) | unitless | nonNull | ((type->bitWidth == 32 || type->bitWidth == 64) && !type->isUnsigned ? DK_KeepsWidthBit : 0);
    if (streq0(type->baseName, "float")) return (TAG_Float + 1) | unitless | nonNull;
    if (streq0(type->baseName, "bool")) return (TAG_Bool + 1) | nonNull;
    if (streq0(type->baseName, "word") && type->nonNull) return (TAG_Word + 1) | nonNull;
    /* (a `char` without `defined` too: it takes a char or undefined - a string, an int, a float from `any` is the ArgumentException, TYPING 4.5) */
    if (streq0(type->baseName, "char")) return (TAG_Char + 1) | nonNull;
    return 0;
}
static int fcDkOfStore(const FcTypeRef* type, const FcExpr* initializer) {
    int kind = fcDkOf(type, initializer);
    if (kind) return kind;
    return type && type->pointerDepth == 0 && type->arrayRank == 0 && type->lambdaSignature == NULL && streq0(type->baseName, "string") ? DK_StringKind : 0;
}
static bool fcDkIsString(int required) { return (required & 0x1F) == DK_StringKind; }
static bool fcDkIsUnitless(int required) { return (required & DK_UnitlessBit) != 0; }
/* the value a variable of a declared kind starts with */
static FcConst* fcDkZeroOf(FcCtx* c, int required, const FcU* unit) {
    switch ((required & 0x1F) - 1) {
        case TAG_Int: return fcMakeIntU(c, 0, unit);
        case TAG_Float: return fcMakeFloatU(c, 0, unit);
        case TAG_Word: return fcMakeWord(c, 0);
        case TAG_Char: return fcMakeChar(c, 0);
        case TAG_String: return fcMakeString(c, "");
        default: return fcMakeBool(c, false);
    }
}

/* The element type a `new int[n]` / `new float[n]` / `new bool[n]` / `new char[n]` is made with (an int or a float of the program's width and no unit): the array is typed with it
 * for good (SPEC 3.1, 8.4.2) - a declaration that takes it does not give it another type */
static int fcArrayNumKindOf(const FcCtx* c, const FcTypeRef* t) {
    int e = fcArrayElemOf(c, t);
    if ((e >= AE_I8 && e <= AE_I64) || e == AE_W64) return AE_I64;
    if (e >= AE_F8 && e <= AE_F64) return AE_F64;
    if (e == AE_Bool || e == AE_Char) return e;
    return AE_None;
}

/* ---- NativeRegistry: the names in the order of their indexes ---- */
typedef struct FcNatives { FcDict* index; FcList* names; } FcNatives;   /* name -> index + 1 */
static void fcNativesInit(FcCtx* c, FcNatives* n) { n->index = fcDictNew(c, FC_KEY_STR); n->names = fcListNew(c); }
static void fcNativesRegister(FcCtx* c, FcNatives* n, const char* name) {
    fcListAdd(c, n->names, (void*)name);
    fcDictPut(n->index, name, FC_IVAL(n->names->count));
}

/* ---- the compiled program (CompiledProgram) and the linked one (LinkedProgram) ---- */
typedef struct FcResourceEntry { const char* name; const uint8_t* data; size_t size; const char* file; } FcResourceEntry;   /* (file: a large one, data NULL - resources.c) */
typedef struct FcCompiled {
    FcChunk* topLevel;
    FcDict* classes;          /* name -> FcRtClass* */
    FcList* externNames; FcList* externSigs;
    FcList* enums;            /* FcEnumType* (Enums.Values: the order of the program's EnumDecls) */
    FcList* resources;        /* FcResourceEntry* */
    FcList* customUnits;      /* FcCustomUnit* */
    FcList* variances;        /* the interfaces with a declared variance or base interfaces (TYPING 3.2), in pairs: the name, one character per type
                               * parameter ('=' none, '+' `out T`, '-' `in T`), then for base interfaces '\x05' and their texts with '$k' for the k-th type
                               * parameter, separated by '\x06' ("+\x05IEnumerable<$0>"); NULL: none (flag 32 of the program file) */
    bool typesHold;           /* the static types of its chunks (typeNotes) were made: they are proofs. An `e.resume()` leaves the statement that threw (SPEC 7.5): what
                               * is read behind it has a value of its type; a field has one type in a class and those derived from it (TC041) */
    bool usesResume;          /* it has a `e.resume()` or a `e.CanResume`: its chunks have their places (ResumeAt, SPEC 7.5) */
    int featureLevel;         /* the feature level of a program read from a file (its header); 0: compiled here - its chunks say it (programfile.c) */
} FcCompiled;

/* Linker's AssemblyInfo as far as a native build needs it (the subsystem, the version info and the icon: #noconsole, #name, #codename, #description, #author,
 * #comments, #icon, #version, #fileversion - the build of PE resources, build/peres.c); the texts are fc8, NULL: not set */
typedef struct FcAsmInfo {
    bool gui;                 /* SubsystemType.GUI (#noconsole) */
    const char* productName; const char* internalName; const char* fileDescription; const char* companyName; const char* comments; const char* iconPath;
    int fileVersion[4], productVersion[4];   /* the four numbers ("0.0.0.0" at first) */
} FcAsmInfo;
typedef struct FcLinked {
    FcCompiled* program;
    int mode;                 /* VmExecutionMode: 0 Debug, 1 Release, 2 Performance */
    int floatWidth, intWidth, wordWidth;
    int arrayWide;            /* 32, 64: the width of a length where it has more bits than `int` (`#arraywidth`); 0 */
    int firstUserSource;
    FcDict* nativeImports;    /* HashSet<string> */
    FcList* packageNatives; FcList* packageNativeLibraries; FcList* graphicsNatives;   /* NULL: none */
    FcList* packageNativeCapabilities;   /* the category of the sandbox of each of packageNatives (a name: "none", "file-read", ..., "unknown"); NULL: none declared (an older program file) */
    FcList* sourceFiles; FcList* sourceHashes;   /* fc8 or NULL entries */
    int optimize;             /* OptimizeFor (a native build, gen/native.c): 0 Speed, 1 Size */
    FcList* sourceModules;    /* "core", then the module of each source (NULL: a source of the program); NULL: none */
    FcDict* moduleDeps;       /* module -> FcList* of the modules it needs; NULL: none */
    FcList* sourceTextHashes; /* the SHA-256 of each processed source (fc8); NULL: none */
    FcAsmInfo* asmInfo;       /* (the directives of the version info; NULL: none - set by the linkers of linker.c and gen/native.c) */
    int stackTrace;           /* (docs/spec/STACKTRACE.md): STM_Off, STM_Calls, STM_Lines (fcLinkTrace) */
    FcList* traceFiles;       /* the name of each source in a trace (fc8, NULL entries: the prelude); NULL: none */
    int noStackGuard;         /* a native build without the check of the stack at the entry of every function (fcLinkStackGuard; 0: with it) */
    bool externResources;     /* a native build: the large resources are objects of their own (build/embedres.c), else arrays in the C */
    int memoryReserve;        /* a native build: 1 + the bytes of the reserve for the OutOfMemoryException (fcLinkMemoryReserve); 0: what the target has */
} FcLinked;
