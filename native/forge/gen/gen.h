/* native/forge/gen/gen.h - the generator bytecode -> C (docs/spec/NATIVE_BACKEND.md, docs/spec/FORGE_C.md). This header: the types of the generator
 * (Func, ClassInfo, Flow, Out, Region, HEntry, StepResult), the decoded instruction (Instr), the target,
 * and the generator itself (FgGen: the state all its files share). Memory: what lives for the whole generation in the arena of
 * the context; a chunk (and the rest of each round of the fixpoint) on the scratch of the context (FcCtx.scratch, fgOnScratch), its flow states too,
 * emptied when it is done - what later chunks and rounds read is made in the arena (FG_PERM). Texts are fc8 as in the frontend; the C the
 * generator writes is ASCII except in comments and #line paths. */
#ifndef FIRE_GEN_H
#define FIRE_GEN_H

/* (one translation unit with the frontend: its macros that would meet names of the generator) */
#undef Check
#define MethodKey fgMethodKey

/* ---- the target (TargetProfile, NativeTarget, EntryPoint) ---- */
typedef struct FgTarget {
    const char* name;
    const char* symbols[4]; int symbolCount;
    int floatWidth, intWidth, wordWidth;
    int optimize;                 /* OptimizeFor: 0 Speed, 1 Size */
    int defaultStackBytes;
    const char* const* imports; int importCount;   /* importCount < 0: all */
    const char* halPackage;
    bool isEmbedded;
    const char* programExtension;
    const char* displayName;
    /* NativeTarget */
    const char* platform;
    const char* const* includes; int includeCount;
    const char* platformPath;
    const char* const* defines; int defineCount;
    const char* entryName; int entryKind; bool entryExternC;   /* EntryKind: 0 Process, 1 Function */
    const char* const* compileArgs; int compileArgCount;
    const char* toolchain;
    bool lineDirectives, supportsThreads;
    bool pointerCalls;            /* NativeTarget.PointerCalls (the PC targets of Open Watcom) */
    /* (the builder) */
    const char* const* linkLibs; int linkLibCount;
    const char* const* toolchains; int toolchainCount;   /* the kinds of toolchain that can build for it; NULL: any */
    int stackTrace;               /* (`"stackTrace"` of fire.native.json, docs/spec/STACKTRACE.md): 1 + STM_*, 0: none */
    int memoryReserve;            /* the bytes of the reserve for the OutOfMemoryException of a small target (docs/spec/STACKTRACE.md section 14), 0: none (a PC has its own) */
    int arrayWidth;               /* (`"arrayWidth"` of fire.native.json, `#arraywidth`): FC_ARRAY_NATIVE, 32, 64; 0: none */
} FgTarget;

/* ---- OpInfo.Decode ---- */
typedef struct FgInstr { int addr; int op; int a[6]; int n; int next; bool checked; } FgInstr;   /* checked: ArithChecked <op> is decoded as the op it stands for (`x += y`, `x++`: what does not fit throws, SPEC 1.1) */
typedef struct FgCode { FgInstr* p; int n; } FgCode;

/* ---- the kinds of a generated function ---- */
typedef enum FgFuncKind { FK_Main, FK_Static, FK_Method, FK_Ctor, FK_Init, FK_Dtor, FK_Lambda, FK_FireBody } FgFuncKind;

/* a set of ints in the order of insertion (dict.c with the int as its key text) */
typedef struct FgIntSet { FcDict* d; } FgIntSet;

typedef struct FgSpecParam { int slot; int kind; int unit; int bits; } FgSpecParam;   /* (bits: NarrowBit - a copy for numbers, NumberCopy) */
typedef struct FgHoist { int target; int* sources; int sourceCount; } FgHoist;

typedef struct FgFlow FgFlow;
typedef struct FgRegion FgRegion;
typedef struct FgOut FgOut;
typedef struct FgCAbi FgCAbi;
/* the C interface of a method (gen/cabi.c): per parameter the static type it has in C (0: a Value), the type of its C return value */
struct FgCAbi {
    int* paramType;
    const char** paramWhat;
    bool leaves;                /* a setter: a check that threw and was resumed leaves it, the assignment at the call has failed */
    const FcConst** paramZero;   /* what the parameter has when its check threw and was resumed, NULL: 0 (SPEC 7.5) */
    const char** paramDemand;
    int* paramWidth;       /* the width a number is checked to before its kind (storeWidth's code: `defined byte`, `defined word`), 0: none */
    int paramCount;
    int retType;
    int exportRet;         /* a function other modules can call: the type of what its entry for them gives (`fx_M_..._x`, ExportedReturn), 0: a Value */
};
typedef struct FgFuncStat FgFuncStat;
typedef struct FgFuncDebug FgFuncDebug;

typedef struct FgFunc {
    const char* name;           /* Name: fire_main, the export, or {Prefix}f{Index} */
    FcProto* proto;
    FcChunk* chunk;
    FgFuncKind kind;
    int index;
    const char* prefix;
    const char* exportName;
    bool external;
    int globalSlotCount;
    FcDict* threadVars;         /* SortedSet<int>: int keys, sorted when enumerated */
    int captureCount;
    FcDict* needsList;          /* HashSet<int> */
    FcList* backJumps;          /* pairs (target, from) of the jumps back: the loops (LazyScopeLists) */
    FcDict* lazyLists;          /* HashSet<int>: the lists of blocks that are made where the block starts (LazyScopeLists), not at the start of the function */
    FcList* hoists;             /* FgHoist* */
    bool needsArgList, accTrack, hasCallTArgs;
    const char* specTArgs;
    FcList* specParams;         /* FgSpecParam*, NULL: none */
    const char* specClassOwner;
    FcList* specClassArgs;      /* fc8, NULL: none */
    const char* code;
    const char* codeArgs;       /* the code as GenerateChunk made it last (before PointerFunction) */
    char* codeOwned;            /* (the text of codeArgs in memory of its own, malloc: replaced when a round makes another, freed once the file has it) */
    FcDict* regions;            /* int (template) -> FgRegion* */
    FcDict* finReturn;          /* HashSet<int> */
    FcDict* finJumps;           /* int -> SortedSet<int> (FcDict of int keys) */
    FgCode decoded;
    const FcChunk* decodedFrom;   /* the chunk `decoded` and `indexOf` are of */
    FcDict* allocates;          /* HashSet<int>: the addresses of the instructions that may allocate and enter no fire function (NoteAllocation), NULL: none */
    FcDict* guardAddr;          /* int slot -> int addr */
    int* indexOf; int indexOfLen;   /* address -> index + 1 (0: no instruction there) */
    FcDict* skipsAt;            /* the operations of a statement a `resume` leaves that have a test (resumed.c StubSkip); NULL: none */
    int settledAt;              /* g->version + 1 when the code was made and nothing it is made from changed on the way: as long as that stays, it is what a new round would make (0: none) */
    FcDict* targets;            /* HashSet<int> */
    FcDict* scalars;            /* SortedDictionary<string,string> (ordinal; sorted when enumerated) */
    FgFlow** entry;
    FgOut* root;
    FgCAbi* cabi;
    const char* csig;
    const char* csigKept;       /* (the last csig, in the context's arena) */
    FgFuncStat* stat;
    bool usesTryTake;
    bool numberCopy;            /* (a copy for arguments that are plain numbers: NumberCopy) */
    int copyCalls;              /* the places that call this copy */
    bool copyInCopy, callsCopy; /* another copy calls it; it calls one: with both it is never part of its caller (two of them could call each other) */
} FgFunc;

typedef struct FgClassInfo { FcRtClass* rc; int id; const char* idText; } FgClassInfo;

/* ---- the flow state (Flow) ---- */
typedef struct FgScope { int id, declared; } FgScope;
typedef struct FgHEntry { FgRegion* region; bool finOnly; } FgHEntry;
struct FgFlow {
    int depth;
    FgScope* scopes; int scopeCount, scopeCap;
    uint64_t refs;
    int types[64];
    uint64_t scalar;
    const char* alias[64];
    uint64_t tempsDirty;
    uint64_t borrowed;
    unsigned short lam[64];     /* the number + 1 of the lambda literal the slot probably holds (0: none known); only a guess, the call tests it (xCallKnownLambda) */
    bool selfAlive;
    signed char topConst;       /* the bool on top of the stack is known: 1 true, 2 false; 0 not (IsOfType of a number whose kind is known) */
    bool topPlain;              /* what is on top of the stack passed the check of `int`, `float`, `bool`, `word`: whatever its unit, nothing owns it (GuardTop) */
    const char** arrays; int arrayCount;   /* immutable: replaced on change */
    FgHEntry* handlers; int handlerCount, handlerCap;
    FgRegion* region;
    int* fins; int finCount, finCap;
};

/* What a program with a `resume` does behind a test of g_unwind that found one (gen/resumed.c): the label the test jumps to, and where the code goes on */
typedef struct FgStub {
    int id, end;                /* its label is U<id>, the end of its instruction U<end>_e */
    const char* exit;           /* the label an exception leaves to */
    const char* to;             /* where it goes on: NULL the end of the instruction, "b" right behind the test, else a label */
    const char* fix;            /* what is done first, NULL: nothing */
    const char* post;           /* what the place has now, into its slot or variable */
    const char* arrays;         /* the typed arrays the code knows, read again */
    bool again;                 /* the place has nothing: the same exception once more */
    int target;                 /* where the statement is over that it leaves, 0: it leaves none */
    bool taken;
} FgStub;
struct FgOut {
    FcList* stubs;              /* FgStub*, NULL: none */
    FcDict* skips;              /* those that leave a statement: what they do -> their number */
    FcBuf code;
    const char* lineDir;
    int dbgLv;
    FcBuf tail;
    FcDict* exits;              /* string -> int */
    int maxDepth;
};

typedef struct FgCatch { const char* type; int addr; } FgCatch;
struct FgRegion {
    int template_;
    FgRegion* outer;
    FgFlow* reg;
    int catchScopeId;
    bool hasFinally;
    int finallyAddr; bool hasFinallyAddr;
    FgCatch* catches; int catchCount;
    int start, end;
    FcDict* exitLabels;         /* SortedSet<int> */
    bool deferCatchRelease, returnExit;
    int tempsOf;                /* `catch expr` (SPEC 7.7): the scope whose statement the operand belongs to - what it made dies when it threw; else NoScope */
    bool tempsMarked;           /* the statement had temporaries before (HT<n>: the last one) */
    FgOut* out;
    FcDict* slotNames;          /* int -> name */
};

/* a step of the flow (StepResult) */
typedef struct FgEdge { int addr; FgFlow* state; } FgEdge;
/* (jumpState: the state at the target of the jump where it is not the one of the instruction behind; jumpTarget2: a second target, 0: none - both of ForeachNext) */
typedef struct FgStep { bool fallsThrough; bool hasJump; int jumpTarget; FgEdge* extra; int extraCount; int jumpTarget2; FgFlow* jumpState; } FgStep;

/* a sorted set of (name, number of arguments): kept as a dict of "name\x01argc", sorted when enumerated */
typedef struct FgNameArgc { const char* name; int argc; } FgNameArgc;

/* ---- modules (gen/modules.c) ---- */
/* ModuleSpec: a library module of the program - its name (`core`, the import key, the import name of a library of the project), the C name, its sources
 * and the classes it declares (in a fixed order: their names) */
typedef struct FgModuleSpec FgModuleSpec;
struct FgModuleSpec {
    const char* name;
    const char* id;
    const char* idPx;           /* id + "_" (Px) */
    int index;
    FcDict* sources;            /* HashSet<int> ("%d" keys, ascending: added in the order of the sources) */
    FcList* deps;               /* FgModuleSpec*: the modules it needs, transitively (in dependency order) */
    FcList* classes;            /* names, sorted ordinal */
    int base;                   /* the program: the class id of the module's first class */
};
/* ModuleFlags: the switches of the generator that hold for the whole program, one bit each in the order of the record (ToString: '0'/'1') */
enum { MF_Exceptions, MF_Threads, MF_Actors, MF_Reflection, MF_Probes, MF_ElementPointers, MF_TryDepth, MF_GlobalOwn, MF_TakeUpwards, MF_TakeEnumerate,
    MF_Json, MF_TimeObj, MF_StringCall, MF_Graphics, MF_Windows, MF_FirstValue, MF_DefinedParts, MF_ArrayParts, MF_Resumes, MF_Count };
/* the natives in C of other files a generator calls (linkage "static": the `fire_cn_` functions) */
typedef struct FgSharedNative { int argc; bool needsList; const char* import; } FgSharedNative;
/* ModuleNeeds: what a library module needs from the program */
typedef struct FgModuleNeeds {
    FcDict* dispatchers;        /* SortedSet<(string, int)>: "name\x01argc" -> FgNameArgc* */
    FcDict* fields; FcDict* fieldAddresses; FcDict* isOf;   /* a set of texts, sorted when enumerated */
    FcDict* targOfs;            /* SortedSet<(string Cls, int Index)> (as FgGen.targOfs) */
    FcDict* operators; FcDict* overloadClasses; FcDict* errorClasses;   /* a set of texts, sorted when enumerated */
    FcDict* refCallSites;       /* HashSet<(string, int)> */
    FcDict* staticFields;       /* SortedSet<(string Class, string Field)>: "class\x01field" */
    FcList* units;              /* const FcU* */
    FcList* enums;              /* const FcEnumType* */
    FcList* excTypes;           /* fc8 */
    FcList* arrClasses;         /* fc8: the texts of its arrays of a class, in the order of its numbers for them (the program decides the entries: fire_arrc_M) */
    FcDict* jsonReads;          /* a set of texts, sorted when enumerated: what its code reads as JSON - "$reads", "$any" (a slot without a class), the declared types */
    FcDict* reflectionNatives;  /* a set of texts, sorted when enumerated */
    FcDict* classes;            /* a set of texts, sorted when enumerated */
    FcDict* madeBy;             /* class -> FcList* of names; NULL: an interface of before */
    FcDict* sharedNatives;      /* SortedDictionary ordinal: function -> FgSharedNative* */
    FcDict* demandedMembers;    /* a set of "module\x01key" (ProtoKey): the functions of other modules it calls, and ... */
    FcDict* demandedLibClasses; /* ... the classes of other modules it has - linkage static at stripping 2-3, where a module keeps only what is asked of it */
} FgModuleNeeds;
/* ModuleOutput: a library module as generated */
typedef struct FgModuleOutput {
    FgModuleSpec* spec;
    const char* body;
    const char* nativeThunks;
    FcList* cppNatives;         /* fc8 */
    FgModuleNeeds* needs;
    uint32_t flags;
    const char* nativesC;
    FcList* exports;            /* fc8 */
    bool jsonEngine;
    FcDict* hostImports;        /* SortedDictionary ordinal: name -> declaration */
    const char* linkC;
    FcList* splitKeys;          /* the body has the marks of the split (FgFuncKey*, in the order of its `func N`); NULL: none */
    bool nativesOwn;            /* linkage static/shared: the natives in C of its import live in its file (nativesC has more than declarations) */
} FgModuleOutput;
/* fgGenerateSources (gen/native.c): the program in C, its natives in C++ (NULL: none), the units of a split program (NULL: one file), the stats */
typedef struct FgSources { const char* program; const char* natives; FcList* units; FcList* funcs; } FgSources;
/* (module, ABI): a plugin's dependencies, the interfaces of linkage "shared" */
typedef struct FgModuleDep { FgModuleSpec* spec; const char* module; const char* abi; } FgModuleDep;
/* ProtoKey: the module and the stable key of a member of a class */
typedef struct FgProtoKey { FgModuleSpec* module; const char* key; } FgProtoKey;
enum { FG_ROLE_SINGLE = 0, FG_ROLE_LIBRARY = 1, FG_ROLE_PROGRAM = 2 };   /* ModuleRole */

/* Linkage "static": what the whole program reaches at its stripping level (2 or 3) - a library module keeps only that, built for this program
 * (docs/spec/NATIVE_BACKEND.md "Größe des Programms"). protos: FcProto* (pointer keys), classes: the names of the classes the program has; more: what
 * a round of the modules found missing (malloc'd - a round lives in a region of its own), merged into the sets after it. */
typedef struct FgDemand {
    FcDict* protos; FcDict* classes; int strip;
    uint32_t flags;             /* the switches of the whole program (CurrentFlags), all its modules in it */
    const void** more; bool* moreIsClass; int nMore, capMore;
} FgDemand;
typedef struct FgGen FgGen;
/* The tables of the output that the code names by a number or a name (FgGen.written, fgTableWritten) */
typedef enum FgTable { FGT_Classes, FGT_Functions, FGT_Dispatchers, FGT_Fields, FGT_StaticFields, FGT_Strings, FGT_Units, FGT_UnitFactors, FGT_TypeArguments, FGT_Arrays, FGT_Enums, FGT_COUNT } FgTable;
struct FgGen {
    FcCtx* c;
    FcLinked* program;
    FcList* natives;            /* the native names */
    const FgTarget* target;
    FcList* units;              /* const FcU*, [0] Unitless */
    bool usesStringCall, usesLibCall;
    FcDict* unitConverters;     /* hidden class -> FgUnitConv* */
    FcList* strings;            /* fc8 */
    FcDict* stringIndex;        /* text -> index + 1 */
    FcDict* globals;            /* HashSet<int> */
    FcDict* writtenGlobals;     /* HashSet<int>: the slots of the program's globals that a function other than the main program writes (or takes the address of) */
    FcDict* promotedGlobals;    /* HashSet<int>: the slots fire_main took as variables of its own (the ones in sharedGlobals are not any more) */
    FcDict* sharedGlobals;      /* HashSet<int>: the slots of the program's globals that some function other than the main program reads or writes (the others live in C variables of fire_main) */
    FcDict* funcByProto;        /* FcProto* -> FgFunc* */
    FcList* funcs;              /* FgFunc* */
    int topConst; bool topPlain;   /* FgFlow.topConst, topPlain before the running step */
    bool holdCallee;            /* the callee of the running OP_Call is to be held by the temporaries - only on the way that calls an unknown lambda (xCallKnownLambda) */
    FcDict* copyCallSeen;       /* "<copy>@<caller>:<address>": counted in FgFunc.copyCalls */
    int numberCopyCount;
    FcDict* lamGuesses;         /* a variable (VarKey) or a field ("F.name") -> the number + 1 of the lambda literal stored there, -1: several */
    FcDict* numberCopies;       /* FcProto* -> how many copies for numbers it has (NumberCopy) */
    FcDict* specFuncs;          /* "proto-pointer\x01key" -> FgFunc* */
    FcDict* classes;            /* name -> FgClassInfo* */
    FcList* classList;          /* FgClassInfo* */
    FcDict* dispatchers;        /* SortedSet<(string, int)>: "name\x01argc" -> FgNameArgc* */
    FcDict* interfaceDispatchers;   /* "iface\x01name\x01argc" */
    FcDict* operators;          /* SortedSet<string> (culture order) */
    FcDict* isOfTypes;          /* SortedSet<string> (culture order) */
    FcDict* hasMembers;         /* a set of texts, sorted when enumerated */
    FcDict* targIds;            /* text -> id + 1 */
    FcDict* targListIds;        /* text -> id + 1 */
    FcDict* arrUnitTArgs;       /* the type arguments of the elements of the arrays with a unit, `float:m`, `int[16]:any` -> the test of the array's type (ArrayTArgOf) */
    FcDict* targOfs;            /* SortedSet<(string Cls, int Index)> */
    const char* pendingNewTArgs;
    const char* pendingNewTArgsText;   /* (the text of the type arguments of the next `new`, when they are constant: ExactObjType) */
    int knownCallResult;        /* (what the CallMethod being made certainly gives, -1: no more than its callee says - ExactCallResult) */
    const char* pendingLambdaTArgs;
    void* argSlots;             /* the FgSC of a SetTypeArgs: where the arguments of its call are (ArgumentValue) */
    FcDict* selectorPaths;      /* the path joined by \x01 -> FgSelectorPath* (Dictionary<string[], string>: insertion order) */
    FcDict* fieldNames;         /* a set of texts, sorted when enumerated */
    FcDict* foreachRaws;        /* "class\x01items\x01count" -> number + 1: the classes with `[RawList]` that a `foreach` reads by an index (ForeachHelpers) */
    FcDict* staticFields;       /* "class\x01field" -> index + 1 */
    FcDict* varRef;             /* key -> 1 */
    int version;
    bool usesOomCatch;   /* a catch block of the program takes the OutOfMemoryException (UseOomCatch) */
    bool usesExceptions, usesThreads, needsTimeObj, usesGraphics, usesWindows;
    int strip;                  /* StrippingLevel */
    FgDemand* demand;           /* a library module built for one program (linkage static, stripping 2-3): what it keeps; NULL: its whole interface */
    bool usesTakeEnumerate;
    bool usesActors;
    FgFunc* cur;
    FgFunc* main;
    FcList* excTypes;           /* fc8 */
    bool usesTakeUpwards, usesElementPointers, usesTryDepth;
    FcBuf initCode;
    FcList* enumList;           /* const FcEnumType* */
    FcDict* unitFactorCaches;   /* SortedSet<(int, int)> */
    FcDict* catchCallbacks;     /* SortedDictionary<string, string> ordinal */
    const char* nativesCode;
    bool usesGlobalOwn;
    FcDict* refCallSites;       /* HashSet<(string, int)> */
    FcDict* lambdaDefaults;     /* HashSet<FgFunc*> */
    FcDict* callTArgTexts;      /* "method\x01argc" -> FcDict* (a set of texts, sorted when enumerated) */
    FcDict* classTArgTexts;     /* class -> FcDict* */
    FcList* objTypeNames;
    FcDict* objTypeIndex;       /* name -> index + 1 */
    bool typeAssert;            /* FIRE_TYPE_ASSERT=1: the C tests every static type the type checker gave (NotedType, cppgenerator3.c) */
    FcList* exactTArgs;         /* the type arguments of the exact object types (ExactObjType): id - 1 -> text */
    FcDict* narrowEligible;     /* name -> NARROW_ALL, NARROW_NONE, NARROW_SOME */
    FcDict* layouts;            /* FcRtClass* -> FgLayout* */
    bool lastSetMayThrow;
    bool usesFieldGives;   /* a store through sf_ whose value is used: the helpers leave what the field took in g_unwind.gave */
    bool setGives;   /* DirectSetField: the value of the assignment is used - what the field took goes back into the slot */
    FcDict* probeTargets;       /* "(cls ptr)\x01member" -> FgProbeTarget* */
    bool probeAnything;
    bool definedTArgs;      /* a type argument `defined int` is named (or made of a `defined T`) */
    bool targSteps;         /* a condition asks deeper in a type argument (`List<List<T>>`): targStep, fireWhereStep */
    const char* guardOwn;   /* the list of the running call, while the guard of a parameter is written (fitsTArgFresh); NULL */
    bool composesDefined;   /* a `defined T` is made at run time */
    bool composesArrays;    /* a `T[]` in a type argument is made at run time */
    bool usesFirstValue;    /* OpCode.FirstValue: the TArgs carry their first values */
    FcDict* varType;            /* key -> type (FC_IVAL(type) | a mark that it is there) */
    FcDict* fieldAddressTaken;  /* a set of texts */
    FcDict* fieldPutTaken;      /* ... of those taken with `&` in an `unsafe` block: `*p = v` is the assignment to the field (FieldPutHelper) */
    FcDict* pointedChecks;      /* the check of what `*p = v` stores into a variable: the function -> its body (PointedCheckFn) */
    FcDict* typeIsOfIds;        /* text -> id + 1 */
    FcDict* externDecls;        /* SortedDictionary<string, string> (culture order of the keys) */
    bool usesInlineC;
    FcDict* restrictedMethods;  /* name -> 1/2 */
    FcDict* restrictedFields;   /* name -> 1/2 */
    FcDict* extensionProtos;    /* NULL until made */
    FcList* errorClasses;
    FcDict* pkgLocks;           /* native -> index + 1 */
    FcDict* arrClasses;         /* text -> id + 1 */
    FcDict* jsonReads;          /* a library: what its code reads as JSON (FgModuleNeeds.jsonReads) */
    FcDict* isOfWritten;        /* NULL until made */
    bool settled;               /* the rounds are over: what is made now is the output */
    bool switchesOnly;          /* Run ends after its first round and returns NULL: only the switches that round shows are asked for (fgLibrarySwitches) */
    unsigned written;           /* a bit for each FgTable that is in the output already */
    FcDict* derivedFieldNames;  /* NULL until made */
    FcDict* setterProtos;       /* NULL until made */
    FcDict* propertyNames;      /* NULL until made */
    bool initNext;
    const char* lineDir;
    bool lineFresh;
    FcDict* lineFiles;          /* int -> literal */
    bool kindsKept;
    bool deadPasses;          /* ClassGuard: a destroyed object passes (the loop variable of `foreach`) */
    FcList* stepStubs;          /* (the instruction that is written: its FgStub*, NULL: none are made) */
    const struct FcResumeAt* stepPlace;   /* its ResumeAt, NULL: none */
    int stepAt;                 /* (its address) */
    const char* stepNever;      /* (it cannot throw, SkipNever: its name, else NULL) */
    const char* stepTo;         /* where its value goes on (NULL: at its end) */
    int stubCount;
    int selfAliveAfter;         /* bool?: -1 null, 0, 1 */
    bool neutralAfter;
    bool noBorrow;              /* the load of this step reads a global that nothing runs while a call is on (cppgenerator3 Step): no holdTemp */
    FcDict* standardNativesWritten;   /* a set of texts OrdinalIgnoreCase (lower case keys) */
    FcDict* knownArrayElem;     /* "funcptr\x01var" -> elem + 1 */
    FcDict* needsDefaults;      /* "name\x01argc" -> 1/2 */
    FcDict* nativeThunks;       /* function -> FgNativeThunk* */
    FcDict* packageNatives;     /* native -> FgPkgNative* */
    FcList* packageImports;     /* FgPkgImportKey* (gen/packages.c) */
    FcStore* store;             /* the installed packages */
    FcDict* instImports;        /* FcPkgImport* -> FgInstImport* */
    FcDict* jsonFields;         /* FcRtClass* -> FcList* of FgJsonField* */
    FcDict* bridgeCache;        /* "bridge\x01import" -> FcDict* */
    /* gen/cabi.c */
    FcDict* cRet;               /* FgFunc* -> int + 1 */
    FcDict* cAbiParams;         /* FgFunc* -> FgCAbi* (NULL value: none) */
    /* gen/debug.c */
    FcDict* funcDebug;
    FcDict* globalNames;        /* int -> name */
    FcDict* hiddenProtos;
    FcDict* protoNames;
    FcDict* dbgLines;           /* the lines with code, "src,line" (sorted when written) */
    /* gen/trace.c */
    FcDict* traceFrameless;     /* function name -> 1: no frame (it cannot throw), 0: a frame */
    FcDict* codeReturns;        /* FcProto* -> what the method certainly gives (CodeReturnType) */
    FcDict* traceCallees;       /* the C names of the functions (fN, fN_c) -> the name */
    int traceCalleesCount;
    FcDict* traceNames;         /* FcChunk* -> its name in a trace */
    /* gen/json.c */
    bool usesJson, callsJsonEngine;
    /* gen/overloads.c, gen/selectors.c */
    FcDict* overloadSelectors;
    FcDict* exactCalls;   /* text -> FgExactCall*: the dispatchers of method references (cppgenerator2.c ExactDispatcher) */
    FcDict* ovClassNames;       /* a set of texts, sorted when enumerated */
    FcDict* ovGenericTests;
    /* gen/packed.c */
    FcDict* rawType;            /* field name -> its packed type */
    FcDict* rawLayouts;         /* FcRtClass* -> the offsets of its packed fields */
    /* gen/plugins.c */
    bool openWorld, plugin;
    /* gen/reflection.c */
    bool usesReflection, usesProbes, reflMembers, reflCall, reflNew;
    FcDict* literalClasses;     /* a set of texts */
    FcDict* literalMembers;     /* a set of texts */
    FcDict* literalChunks;      /* a set of FcChunk* */
    FcDict* reflectionMethodNames;   /* NULL until made */
    int rfListIndex;
    FcDict* reflNativesUsed;    /* a set of texts, sorted when enumerated (gen/modules.c: the reflection natives a module calls) */
    /* gen/split.c */
    int splitMode;              /* -1 not set, 0 Off, 1 On, 2 Auto */
    FcList* splitUnits;         /* FgSplitUnit*, NULL: one file */
    FcList* splitHidden;        /* a DLL or its program in units: the names only its own units may see (nbLinkDlls) */
    FcList* splitKeys;          /* a library module with the marks of the split (linkage shared, GenerateStatic): the key of each `func N` (FgFuncKey*) */
    /* gen/stats.c */
    bool collectStats;
    /* calls through pointers (gen/misc.c) */
    FcDict* pointerFuncs;
    /* modules (gen/modules.c, gen/moddispatch.c, gen/staticlinkage.c, gen/plugins.c) */
    int role;                   /* ModuleRole: 0 Single, 1 Library, 2 Program */
    bool separate, dll;
    const char* libraryHead;
    const char* moduleBodies;
    FgModuleSpec* self;         /* the module this generator makes (a library) */
    FcDict* modules;            /* name -> FgModuleSpec* (the program: all; a library: the modules it needs and itself) */
    FcDict* moduleOfSource;     /* int -> FgModuleSpec* */
    bool hasForced; uint32_t forced;   /* the switches the modules agreed on (ModuleFlags?) */
    FcList* libraries;          /* FgModuleOutput* (the program), NULL: none */
    FcDict* protoKeys;          /* FcProto* -> FgProtoKey*, NULL until made */
    FcDict* foreignClasses;     /* name -> FgClassInfo* */
    FcDict* usedModules;        /* FgModuleSpec* (pointer keys) */
    FcDict* fixedIds;           /* name -> id + 1, NULL: ids by demand */
    int nextClassId, progBase;
    FcDict* demandedClasses;    /* a set of texts, sorted when enumerated */
    FcDict* madeBy;             /* SortedDictionary<string, SortedSet<string>> ordinal: owner -> FcDict* */
    const char* demandOwner;    /* NULL: outside a function body */
    bool keeping;
    FcList* extServed;          /* FgClassInfo*, NULL until made */
    FcDict* libDispatchers;     /* HashSet<(string, int)> */
    FcDict* libFields; FcDict* libFieldAddresses;
    bool tablesAll;
    FcDict* externTables;       /* a set of texts */
    FcDict* fieldChecks;        /* the functions that check a value for a field by its type -> their code (FieldCheckFn) */
    FcBuf fieldDescs;           /* the descriptions of the fields (ModFieldHelpers) */
    FcDict* libraryClassTables; /* "module\x01class" -> table name */
    FcBuf libraryTablesCode;
    FcDict* sharedNatives;      /* SortedDictionary ordinal: function -> FgSharedNative* */
    FcDict* hostImports;        /* SortedDictionary ordinal: name -> C declaration */
    FcDict* hostArrays;         /* a set of texts */
    const char* libraryThunks;
    FcList* pluginDeps;         /* FgModuleDep* (module, abi) */
    FcList* pluginStaticInits;  /* FgPluginInit*: the static initialisers of a plugin's classes */
    const FcCompiled* pluginProgram;   /* a plugin: the whole program (the order of its static initialisers - the view has no top level) */
    FcList* sharedAbis;         /* FgModuleDep* with the spec (linkage "shared"), NULL: none */
    FcList* dllModules;         /* FgModuleOutput*, NULL: none */
    const char* runtimeKey;
    const char* toolchainStamp;
    /* the caches of the queries (RuntimeClass, DeclaredType) */
    FcDict* rtNames;            /* FcRtClass* -> FcList* (FlattenedFieldNames) */
    FcDict* rtIndex;            /* FcRtClass* -> FcDict* (FieldIndex: name -> index + 1) */
    FcDict* rtCands;            /* "class\x01name\x01argc" -> FgCands* */
    FcDict* specCache;          /* text -> FgSpec* */
    FcDict* condCache;          /* text -> FgCond* */
    FcDict* instances;          /* FcRtClass* -> FcList of FgClassInfo*: InstancesOf, for instancesAt classes of classList */
    int instancesAt;
    FcDict* openMethods;        /* "class\x01method\x01argc" -> FgFound*: OpenCall */
    FcDict* openCalls;          /* the name of the function -> FgOpenCall*: OpenCall */
    FcDict* numberCalls;        /* the name of the function -> FgNumberCall*: NumberCall */
    FcDict* standAlone;         /* an import and all of them -> 1/2: NativesStandAlone (no/yes) */
    FcDict* nativeImportOf;     /* native -> import key */
    FcDict* decodedChunks;      /* FcChunk* -> FgCode*: the instructions of a chunk, decoded once (fgDecodedOf) */
    /* the flow states of the chunk that is being generated (in its scratch, fgFlowAlloc; this arena only without one) */
    FbArena flowArena;
    /* what the generation of a chunk needs only while it runs (keys of lookups, sorted lists of its locals, the copies of a list it walks): only its
     * allocations are used (FG_TMP), in a scratch of its own (fcScratchNewOwned), emptied when the chunk and when the round is done */
    FcCtx tmp;
    int permDepth; bool permSaved;   /* FG_PERM */
};

typedef struct FgSelectorPath { const char* name; FcList* path; } FgSelectorPath;
typedef struct FgUnitConv { int index; FgFunc* to; FgFunc* from; } FgUnitConv;

/* an exception of the generator: NativeNotSupportedException (FC_ERR_NOTSUPPORTED with the message) */
#define FG_FMT(...) fcFmt(g->c, __VA_ARGS__)
#define FG_TMP (&g->tmp)
/* what a chunk registers for later chunks and rounds (functions, classes, dispatchers, strings, units, the C interface, ...): in the context's arena,
 * not in the scratch of the chunk (GenerateChunk) - FG_PERM(expression) */
static inline void fgPermIn(FgGen* g) { if (g->permDepth++ == 0) { g->permSaved = g->c->scratchOn; g->c->scratchOn = false; } }
static inline void fgPermOut(FgGen* g) { if (g->permDepth > 0 && --g->permDepth == 0) g->c->scratchOn = g->permSaved; }
static inline void* fgPermValue(FgGen* g, void* v) { fgPermOut(g); return v; }
#define FG_PERM(T, expr) (fgPermIn(g), (T)fgPermValue(g, (void*)(expr)))
#define FG_PERM_DO(stmt) do { fgPermIn(g); stmt; fgPermOut(g); } while (0)
#define FG_HELPER_OUT g->c   /* (the fixpoint makes the helpers on the scratch: their text goes with it) */

#endif
