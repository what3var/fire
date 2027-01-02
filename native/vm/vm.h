/* fire VM in C (docs/spec/VM_C.md): the structures of a loaded program and of the interpreter.
 *
 * A program is what the .fbc file holds (docs/spec/BYTECODE.md, section 48), read into an arena (vm_load.c). The interpreter (vm_run.c) runs it on the
 * runtime of the native backend (native/runtime/fire_rt.h): its values are the runtime's `Value`s, its objects the runtime's `Obj`s with class descriptors that
 * the loader registers at run time, its scopes own through the runtime's `OwnList`s, its exceptions go through the runtime's handler stack (`Handler`,
 * `throwValue`, `resumeThrow`). What only the VM needs lives here, in side tables of the VM - nothing is added to the runtime's structures.
 *
 * The names follow the program model of the compiler (forge/bytecode.c: runtime classes, protos, chunks). */
#ifndef FIRE_VM_H
#define FIRE_VM_H

/* A small target: without the joined instructions, with small tables (docs/spec/VM_C.md, "Kleine Ziele") */
#if !defined(FIRE_VM_SMALL) && (defined(ESP_PLATFORM) || defined(ESP8266))
#define FIRE_VM_SMALL 1
#endif

/* The instructions (native/tables/opcodes.def) */
enum {
#define FIRE_OP(name, number, operands, feature) OP_##name = number,
#include "../tables/opcodes.def"
#undef FIRE_OP
    OP_COUNT_
};

typedef struct VmProto VmProto;
typedef struct VmClass VmClass;
typedef struct VmProgram VmProgram;
typedef struct VmExtern VmExtern;

/* A try's template (HandlerTemplate): its catch clauses (the type by name, the address of the catch block), its finally and the HandlerInfo the runtime's
 * throwValue reads. */
typedef struct VmHandlerT {
    uint32_t ncatch;
    const char** types;     /* NULL: no type (catches every exception) */
    uint32_t* addrs;
    int32_t* typeIds;       /* the catch type of the runtime (FIRE_EXC_ANY or the id of the class + 1), set on first use */
    int32_t finallyAddr;    /* -1: none */
    bool resolved;
    bool isExpr;            /* `catch expr` (SPEC 7.7), not a `try` statement: what the operand made dies when it threw (vmUnwind) */
    HandlerInfo info;
} VmHandlerT;

typedef struct VmChunk {
    const uint8_t* code;
    uint32_t ncode;
    Value* k;               /* the constants as values of the runtime (a string: an immortal Str owned by the program) */
    const char** kname;     /* a string constant as an interned UTF-8 name (field, method and class names are string constants), else NULL */
    uint32_t nk;
    uint32_t* units;        /* the chunk's unit table: the unit ids of the runtime */
    uint32_t nunits;
    VmProto** fn;
    uint32_t nfn;
    VmHandlerT* handlers;
    uint32_t nhandlers;
    int32_t* lines;         /* (offset, source, line) triples, NULL without line tables */
    uint32_t nlines;
    VmClass* owner;         /* Chunk.OwnerClass: the class whose code it is (access checks), NULL at the top level */
    /* the debugger (vm_debug.c): the names of the variables a DeclareLocal makes, by the offset of the instruction, and of the parameters (slots of the
     * function's top level) - Chunk.DebugLocalNames */
    const char** declNames;
    uint32_t ndeclNames;
    const char** localNames;
    uint32_t nlocalNames;
    /* inline caches by code offset (made on first use): the class id seen last and what it resolved to */
    uint32_t* icCls;
    void** icPtr;
    /* stack traces (vm_trace.c): the function's name (TraceNames), its descriptors - one per source its lines are in, the last one without a file */
    const char* traceName;
    struct FireFnInfo* traceFns;
    int32_t* traceSrcs;
    uint32_t ntraceFns;
    uint8_t fused;          /* it was called already: its instructions are joined (vm_fuse.c) */
    struct VmBlocks* blocks;   /* its blocks, when some of them have no scope of their own (vm_block.c); NULL: every block is a scope */
} VmChunk;

struct VmProto {
    VmChunk* chunk;
    const char* name;       /* the method's name (for messages), NULL for a lambda */
    int32_t nparams;
    VmProto** defaults;     /* per parameter its default value (a function without parameters), NULL entries: none */
    uint32_t ndefaults;
    uint8_t access;         /* 0 none (public), 1 public, 2 private, 3 protected */
    uint8_t isStatic, readsOnly;
    uint64_t refMask, captureCopyMask, captureMovedMask;
    const char** paramTypes;   /* the overload descriptors (Overloads: "k:int", "c:Dog", "i:IShape", "g:T", ""), NULL: none */
    uint32_t nparamTypes;
    const char** paramSigs;    /* per parameter the signature behind its kind (SPEC 5.4.3: "int[]", "List<int>", "(int lambda<int>)"), NULL: none at all / none here */
    const char** paramOps;     /* per parameter the run-time test of that full type ("Aint[]", "G", "N", "D<spec>", "P<spec>", "L2", "U<demand>"), NULL: none */
    const char* fieldGetterOf;
    const char** paramNames;
    uint32_t nparamNames;
    int32_t typeParamCount;
    uint8_t captures;          /* a lambda: how many values it captured (the slots behind its parameters), known when one was made (MakeLambda) */
    uint8_t quick;             /* a call of it needs nothing a call without specializations and type parameters does not (vmPushQuick); 0 before the first call */
    uint8_t aside;             /* a call looks before it begins (vmCallAside): 1 it has specializations, 2 it begins with RawAdd, 4 where its array lies is known (rawAt) */
    uint16_t rawAt[2];         /* RawAdd: the slots of the array and of the number of elements in an object of its class */
    uint8_t rawNum;            /* RawAdd: the number type argument read last (rawArg, its text: "int:cm"): 0 none, 1 with one unit, rawUnit */
    uint32_t rawUnit;
    const char* rawArg;
    VmProto** specs;           /* specializations (`Add<int>`), NULL: none */
    uint32_t nspecs;
    uint32_t specCls, specFits, specDefined;   /* the class (+ 1) and the type arguments a specialization was chosen for last, and which ones fit them (a bit each) */
    const void* specTArgs;
    const char* specOwner;
    const char** specArgs;
    uint32_t nspecArgs;
    int64_t specDefinedMask;
    struct VmDirect* direct;   /* what the places that call it found for a class (vm_run.c) */
    const uint8_t* specParamKinds;   /* per parameter of a specialization its DeclaredKind (NULL: none) */
    uint32_t nspecParamKinds;
    VmClass* owner;            /* the class whose member it is (NULL: a lambda or the top level) */
    VmClass* declaring;        /* the class that declares it (for a method: owner) */
    const char** selectorPath; /* a lambda `c => c.radius`: the member chain (reflection; NULL: none) */
    uint32_t nselectorPath;
};

typedef struct VmField { const char* name; VmProto* init; } VmField;
/* An attribute (`[JsonName("x")]`, AttributeMeta): its name, the texts of its arguments, their values as JSON (a value the compiler did not know: undefined). */
typedef struct VmAttr { const char* name; const char** texts; uint32_t ntexts; const char* json; } VmAttr;
/* A member as reflection describes it (MemberMeta): name, kind ("field", "property", "method", "constructor"), type, access, flags (1 static, 2 readonly, 4 can
 * read, 8 can write), unit, parameter names and types, attributes. */
typedef struct VmMember {
    const char* name; const char* kind; const char* type; const char* access;
    uint8_t flags;
    const char* unit;
    const char** pnames; uint32_t npnames;
    const char** ptypes; uint32_t nptypes;
    VmAttr* attrs; uint32_t nattrs;
} VmMember;
/* What the compiler wrote for reflection about a class (ClassMeta; NULL: nothing - a class the program does not reflect). */
typedef struct VmMeta {
    VmMember* members; uint32_t nmembers;
    const char** baseNames; uint32_t nbaseNames;
    VmAttr* attrs; uint32_t nattrs;
    const char** declIfaces; uint32_t ndeclIfaces;
} VmMeta;
/* FieldInfo: what a field declares (its unit, kind, class, typed array, access) */
typedef struct VmFieldInfo {
    const char* name;
    const char* requiredUnit;  /* the unit's text, NULL: none */
    uint32_t unitId;           /* the unit of the runtime (0xFFFFFFFF: none) */
    uint8_t requiredKind;      /* DeclaredKind */
    uint16_t width;            /* the width of a number (storeWidth), 0: none */
    const char* requiredType;
    uint32_t requiredArray;
    const char* requiredArrayType;
    const char* arrayOfParam;
    uint8_t flags;             /* 1 derivedDefined, 2 static */
    uint8_t access;            /* 0 public, 1 private, 2 protected */
    const char* typeText;
    VmAttr* attrs;             /* its attributes (NULL: none) */
    uint32_t nattrs;
    struct FireFieldPtr* putPtrs;   /* `&obj.x` in an `unsafe` block: how it is written (vmPtrPut) */
    void* fieldPtr;            /* `&obj.n` of a field declared `defined`: its FireFieldPtr (made on first use) */
    /* a store whose place in the code knows the field (vm_run.c, vmFieldFits): its index in an object + 1, and its unit and its type as they are looked up (0, NULL: not used yet) */
    uint32_t index;
    uint8_t plain;             /* 1: looked at; 2: a plain int, 4: a plain float goes in as it is (vmFieldFits) */
    struct VmDemand* demand;
    struct VmSpec* spec;
} VmFieldInfo;
typedef struct VmMethod { const char* name; VmProto** ov; uint32_t nov; } VmMethod;
typedef struct VmCtor { int32_t arity; VmProto* p; } VmCtor;

/* Candidates: the methods a call of `name` with `argc` arguments may reach, the first the one without overloading by type. */
typedef struct VmCands { const char* name; int32_t argc; VmProto** protos; VmClass** declaring; uint32_t n; bool runtimeChoice; struct VmCands* next; } VmCands;

/* The operators an object on the left can have as a method with one parameter (VmClass.noOps: a bit each, at most 32); their names: vmOperatorNames */
enum { VOP_ADD, VOP_SUB, VOP_MUL, VOP_DIV, VOP_MOD, VOP_POW, VOP_AND, VOP_OR, VOP_XOR, VOP_SHL, VOP_SHR, VOP_USHR, VOP_EQ, VOP_NE, VOP_LT, VOP_LE, VOP_GT, VOP_GE, VOP_COUNT_ };

enum { VC_ACTOR = 1, VC_FROZEN = 2, VC_REFLHELPER = 4, VC_KEEP = 8, VC_NOTSER = 16, VC_NOCOPY = 32 };

struct VmClass {
    const char* name;
    uint32_t baseRef;       /* 0: none, else index + 1 in the program's classes */
    VmClass* base;
    uint8_t flags;          /* VC_* */
    const char** interfaces;
    uint32_t ninterfaces;
    const char** ifaceTArgs;  /* NULL: none; else per interface the texts of the type arguments the class gives it ("$0", "int", "KeyValuePair<$0,$1>",
                               * separated by \x06) or NULL (raw) - DECISIONS Nachtrag 19.12.2026 (3) */
    const char** baseTypeArgs;
    uint32_t nbaseTypeArgs;
    VmField* fields;        /* its own instance fields */
    uint32_t nfields;
    VmFieldInfo* finfo;
    uint32_t nfinfo;
    const char** layout;    /* the fields of an object: the base's first (interned names; index = the Value slot of the runtime's Obj) */
    uint32_t nlayout;
    const char** snames;    /* static fields: staticValues, then staticFields */
    Value* svals;
    VmProto** sinit;
    uint32_t nstatic;
    const char** readonlyStatics;
    uint32_t nreadonly;
    VmMethod* methods;
    uint32_t nmethods;
    VmCtor* ctors;
    uint32_t nctors;
    VmProto** xctors;       /* extraConstructors (overloads by type) */
    uint32_t nxctors;
    VmProto* dtor;
    VmCands* cands;         /* the candidates computed so far */
    uint32_t noOps;         /* the operators (bits 1 << VOP_...) it is known not to have, nor its bases: `n == undefined` looks for none again (vmBinaryOperator) */
    uint32_t id;            /* the class id of the runtime (index into g_classDescs) */
    int32_t typeParams;     /* the number of type parameters (a generic class `List<T>`: 1), from its mangled name or its base's */
    bool isException;       /* Exception or derived from it */
    bool hasDtor;           /* it or a base has a destructor */
    bool layoutDone;
    VmMeta* meta;           /* reflection (NULL: none) */
    struct VmThisReads { const char* key; const char** reads; uint32_t n; } * thisReads;   /* (NULL: none) */
    uint32_t nthisReads;
    OwnList* plOwn;         /* a class of a fire plugin: the plugin's own global scope (its static fields' objects, docs/spec/PLUGINS.md); NULL: the program's */
};
typedef struct VmThisReads VmThisReads;

typedef struct VmUnitDecl { const char* converter; const char* ulconverter; } VmUnitDecl;

struct VmProgram {
    struct FireFieldPtr* varPtrs;   /* `&x` of variables with a type: the checks of what is written through the pointer (vmVarPtr) */
    FbArena arena;
    FbInterns interns;
    const char** names;     /* the table of names of the file, interned */
    uint32_t nnames;
    uint32_t* unitIds;      /* the file's unit table: index -> the unit id of the runtime */
    uint32_t nunits;
    UnitInit* unitInit;     /* (the table given to the runtime: unitRows rows) */
    uint32_t unitRows;
    const char* convClasses[16];   /* the classes of the conversion functions of units (`coerce`): To/From, by the index the runtime's unit rows name */
    uint32_t nconv;
    const char* dimNames[FIRE_NDIMS];
    uint32_t ndims;
    struct VmCustomUnit { const char* name; const char* symbol; bool prefixed; int32_t dims[FIRE_NDIMS]; double scale, offset; } * customUnits;
    uint32_t ncustomUnits;
    FireEnum* enums;        /* the file's enum table: g_enums while the program runs */
    uint32_t nenums;
    VmClass** classes;
    uint32_t nclasses;
    FbMap classByName;      /* the program's table: name -> class */
    const char** nativeImports;
    uint32_t nnativeImports;
    const char** packageNatives;   /* the natives behind the fixed ones (natives.def): those of the packages and libraries the program imports */
    uint32_t npackageNatives;
    const char** packageNativeCaps;   /* the capability category of each of them (docs/spec/SANDBOX.md), NULL: the file declares none */
    uint32_t npackageNativeCaps;
    const char** packageLibraries; /* per package native the file name of its library ("@host": the VM runs it) */
    uint32_t npackageLibraries;
    struct VmExtern { const char* name; const char* lib; const char* signature; bool inlineC; const char* displayName; void* fn; } * externs;   /* `extern` (SPEC 8.1) */
    uint32_t nexterns;
    struct { const char* name; const uint8_t* data; uint32_t len; } * resources;
    uint32_t nresources;
    VmChunk* top;
    uint8_t arrayWide;   /* 32, 64: the bits of a length where they are more than those of `int` (`#arraywidth`); 0 */
    uint8_t mode, floatWidth, intWidth, wordWidth;   /* mode: 0 Debug, 1 Release, 2 Performance */
    const char* opNames[VOP_COUNT_];   /* the names of the operators, interned on first use (vmBinaryOperator) */
    VmClass* extClass[16];  /* the base-type extensions by the runtime's kind (`class extends string`: "$string") */
    /* the strings of the constants (immortal Str, freed with the program) */
    Str** strs;
    uint32_t nstrs, capStrs;
    FbMap constStrs;        /* the texts the VM makes a constant string of at run time (vmConstStrUtf8): text -> its Str, made once (not on every `new int[n]`) */
    /* the debugger (vm_debug.c): the first source of the program itself, the files and SHA-256 of the sources (NULL: the file has none) */
    int32_t firstUserSource;
    struct VmChunk** chunks;   /* every chunk of the program (the debugger: the lines with code) */
    uint32_t nchunks;
    const char** sourceFiles;
    const char** sourceHashes;
    uint32_t nsources;
    /* stack traces (docs/spec/STACKTRACE.md, vm_trace.c): the setting (FIRE_TRACE_*: the flag "trace" of the file, off without it), the name of each source
     * in a trace (NULL: the prelude), the threads started so far (`Fire #1`) */
    uint8_t stackTrace;
    const char** traceFiles;
    uint32_t ntraceFiles;
    fire_atomic32 nthreads;
    /* fire plugins (vm_plugin.c): the interfaces of the library modules (flag 8 of the file) a plugin is checked against */
    bool hasModules;
    const char** moduleNames;
    const char** moduleAbis;
    uint32_t nmodules;
    /* the declared variance of its interfaces (flag 32 of the file, TYPING 3.2): the name and one character per type parameter ('=' none, '+' `out T`,
     * '-' `in T`) - for the relation of type arguments at run time (vm_run.c) */
    const char** varianceNames;
    const char** varianceTexts;
    uint32_t nvariances;
};

/* ---- the interpreter ---- */

/* A scope (BYTECODE 3): dynamic slots, and as an owner two lists of the runtime - what it owns (`own`, marked with the height of the temporary pool when
 * it was entered) and the statement temporaries (`temp`, SPEC 2.1). */
typedef struct VmBlock VmBlock;
typedef struct VmScope {
    struct VmScope* parent;
    Value* slots;
    uint32_t n, hi, cap;    /* n: the slots declared so far (DeclareLocal takes the next); hi: the slots in use (one written before its declaration) */
    uint8_t pinned;         /* `&x` took the address of one of its slots: they outlive the scope (2: the global scope - it ends with the program) */
    OwnList own;
    OwnList temp;
    struct VmBlock* blocks; /* what the blocks in it that have no scope of their own own, the innermost first (vm_block.c); NULL: nothing */
    struct VmScope* nextFree;
    const char** names;     /* the debugger (vm_debug.c): the names of the slots below `nnames` (the DeclareLocal that made each), NULL: none */
    uint32_t nnames, capNames;
} VmScope;

enum { FR_TOP, FR_CALL, FR_CTOR, FR_BASECTOR, FR_NESTED, FR_CATCH };
enum { RM_PUSH, RM_VALUE, RM_DROP };

typedef struct VmHandlerRec VmHandlerRec;
typedef struct VmFrame {
    VmChunk* chunk;
    const uint8_t* ip;
    VmScope* scope;         /* the current scope */
    VmScope* base;          /* the scope of the call (parent: the global scope); for a catch block the catch's scope */
    Value self;
    VmProto* proto;         /* the function it runs (NULL: the top level, a catch block) */
    TArgs ctargs;           /* the type arguments of the call of a generic method (NULL: none) */
    uint32_t spBase;
    uint8_t kind;
    uint8_t catchEnded;     /* a catch block: its scope is left - the next Jump leaves the catch */
    uint8_t retMode;        /* what the caller gets on return: RM_PUSH the result, RM_VALUE `after` instead (a setter, SetIndex), RM_DROP nothing */
    Value after;
    uint32_t opJump;
    FrzInit frzNode;        /* (the link of frzInit: the frames never move, so a frozen object costs no memory of its own while it is made) */
    FrzInit* frzInit;       /* a constructor of a frozen object: the frozen object counts as being constructed while it runs (fire_rt.h frzInit) */        /* an operator of an object stood for a JumpIfNot (catchEnded bit 1): where its false result jumps to */
    VmHandlerRec* rec;      /* a catch block: the handler it belongs to */
    uint32_t nfin;          /* the finally blocks this frame is in (their records on the VM's stack of finally records) */
    uint32_t accBase;       /* property accessors (SPEC 2.2): g_acc.top when the call began - what its `this` took over in it lies above */
    uint8_t nheld;          /* the arguments the call took over from its caller (a call's result, `take x`): they die after its locals (vmLeaveTo) */
    Value held[6];
    OwnList* holdTo;        /* with `held`: what the call did not keep is left in this list (the statement of a probed assignment), not destroyed at its end */
} VmFrame;

/* A `try` that is registered: the runtime's Handler (first: the runtime hands it back as the target of an unwinding) and where the try lives. */
struct VmHandlerRec {
    Handler h;
    struct Vm* vm;
    VmHandlerT* t;
    int32_t frame;          /* the index of the frame that owns the try */
    VmScope* scope;         /* its scope when the try began */
    uint32_t sp;            /* the height of the operand stack then */
    const Owned* lastTemp;  /* `catch expr`: the last temporary of the statement then */
    uint32_t extraExits;    /* a catch that leaves more scopes after its own (break/continue out of a catch) */
    uint64_t token;         /* while its catch block runs: the throw it handles (the runtime's Pending.token) */
    bool inCatch;           /* its catch block runs (a finally of the try still runs after it) */
    uint32_t ncarry;        /* the values the catch block pushed after its end (the completion of a finally: EnterFinallyNormal, PushJump) */
    Value carry[4];
    struct VmScope* deferred;   /* the catch block's own scope, left: it dies when the owner leaves the try's scope - after the scopes of the throw site
                                 * (SPEC 2.3; the generator: DeferCatchRelease) */
    VmHandlerRec* nextDead; /* given up (its catch block ended with another exception): freed at the next landing */
    VmHandlerRec* nextStepped;  /* a throw stepped over it (vmStepOver): freed with its frame */
    bool stepped;
    const VmChunk* exitChunk;   /* its catch block left (by a return, a jump, its end): where - the place of what dies with the throw site after it, as if
                                 * the frames of the throw site were gone while the catch block runs (vm_dangle.c) */
    const uint8_t* exitIp;
};

/* A finally block that runs (EnterFinallyNormal, or an exit through it): what happens at its EndFinally. */
typedef struct VmFinally { uint8_t kind; uint32_t label; Value value; int32_t frame; VmScope* scope; uint32_t sp; } VmFinally;

/* A pointer of the VM in a Value (the hidden proto of a lambda, the arguments of a thread's start): an int of 64 bits - `#intwidth 32` would cut a plain Int. */
#define VM_PTRV(p) IntW((int64_t)(uintptr_t)(p), 0, 64)

#define VM_STACK 65536u
#define VM_FRAMES 8192
/* The guards of the VM (VM_C.md "Die Wächter"): a call that would go past the soft limits of the frames or the operand stack throws the
 * StackOverflowException; while one is being handled the limits are the hard ones (the room for its catch block), past them the program ends (fire_crash). */
#define VM_FRAMES_SOFT (VM_FRAMES - 512)
#define VM_FRAMES_HARD (VM_FRAMES - 16)
#define VM_SP_SOFT (VM_STACK - 8192u)
#define VM_SP_HARD (VM_STACK - 1024u)
#define VM_FINALLY 256

typedef struct Vm {
    VmProgram* prog;
    Value* stack;
    uint32_t sp;
    VmFrame* frames;
    int32_t nframes;
    VmScope* global;
    VmScope* freeScopes;
    VmBlock* freeBlocks;
    Handler bottom;         /* catches what nothing else catches: the script ends (no exit) */
    HandlerInfo bottomInfo;
    int32_t bottomTypes[1];
    int failed;             /* 1: an unhandled exception, 2: a run-time error of the runtime (fatal) */
    int ending;             /* the end of the script: its scopes and globals are destroyed now; an exception that a destructor throws there is the unhandled one (SPEC 7.6) */
    int quiet;              /* the script is being torn down after a failure: no destructors */
    int terminated;         /* terminate(code): the script ends with this code */
    int exitCode;
    Value ret;              /* the result of a nested run */
    Value callGives;        /* a call that could not begin and was resumed: what it gives (g_vmUnwindStub) */
    bool callFails;         /* the frame of a call that cannot begin is on top: the place of the exception is the call (fire_resumeWanted, vmResumedPlace) */
    uint64_t copyMask;      /* CopyArgs: how the arguments of the next call go in */
    OwnList* holdNext;      /* the next call (a setter that a probed assignment calls): what it took over and did not keep goes to this list when it ends, not to its end */
    TArgs pendingTArgs;     /* SetTypeArgs: the type arguments of the next `new` / call / lambda */
    uint8_t pendingTArgsFor;
    uint8_t pendingExplicit;    /* SetTypeArgs 3: the call names its type arguments (`M<string>(x)`) - a generic overload is meant */
    uint32_t pendingTArgsN;
    const char* pendingArgNames;
    uint8_t ovError;            /* the choice of the last call found no overload for a reason of its own (SPEC 5.4.3) - 1: an argument is an array without an
                                 * element type and no `any[]` parameter takes it, 2: a lambda two overloads take alike; the call raises its ArgumentException
                                 * (vmOvRaise). 0: none */
    const char* ovErrorName;    /* ... the name of the method */
    struct VmProto* ovErrorFor; /* ... the candidate the choice gave in its place (vmPushCall raises when it is called) */
    const char* pendingExact;   /* OverloadHint "\x02..." (a method reference, SPEC 4.2.2): the next call goes exactly to the overload of this signature */
    bool initNext;          /* InitNext (`with`): the store that follows writes a frozen object that is being made */ /* ArgNames: the names of the next call's arguments */
    VmHandlerRec* dead;     /* handlers whose catch block was left by another exception (the runtime may still read them until its throwValue returns) */
    VmHandlerRec* stepped;  /* handlers a throw stepped over: they have no catch block for it, one further out runs (vmStepOver) */
    jmp_buf* exitJump;      /* the runtime's exitNow (FIRE_VM): back to the runner of the script */
    int32_t frameLimit;     /* the guards: VM_FRAMES_SOFT, VM_FRAMES_HARD while a StackOverflowException is being handled (vmGuardTrip) */
    uint32_t spLimit;       /* ... VM_SP_SOFT, VM_SP_HARD */
    uint8_t traceSkip;      /* ... the frame of the call that tripped them is not part of the trace (a native build throws before the callee's frame) */
    VmFinally fin[VM_FINALLY];
    uint32_t nfin;
    /* the class descriptors and catch types this program registered */
    FireClassDesc* descs;
    int32_t** excTypes;
    VmClass** byId;
    uint32_t nids;
    const char** ifaces;    /* the interfaces a catch clause can name: catch type VM_IFACE_TYPE + index (excTypes of a class: its chain's, then its interfaces') */
    uint32_t nifaces;
    uint32_t firstId;
    /* the previous state of the runtime's tables this program replaced (units, enums) */
    const FireEnum* savedEnums;
    uint32_t savedEnumCount;
    /* the interned type arguments (VmTArg) */
    struct VmTArg* targs;
    int argc; char** argv;
    /* threads (vm_threads.c): every strand that runs code of the program - the main program, a fire thread, a lambda that the runtime
     * runs on a thread of its own (a task of `await [...]`) - has a Vm of its own (its stack, frames, scopes, finally records); what belongs to the
     * program (the classes, the interned type arguments) is the main program's (`top`). A fire thread's global scope holds its own slots: the slots
     * below `sharedCount` are the main program's globals. */
    struct Vm* top;
    struct VmPinned { Value* slots; uint32_t hi; struct VmPinned* next; } * pinned;   /* the slots of left scopes a pointer may still reach (to the end) */
    uint32_t sharedCount;
    int32_t low;            /* the lowest frame of what runs: 0, for a handler of a window that waited and goes on its own first one - what lies below it are
                             * no frames of it (vm_group.c) */
    uint8_t isStrand;       /* not the main program */
    uint8_t awaitNext;      /* AwaitReply: the next method call on an actor gets a way back (`await a.M()`) */
    struct VmDbg* dbg;      /* the debugger's state of this strand (vm_debug.c), NULL: none */
    char* threadTrailer;    /* a fire thread: the line that ends the traces of its exceptions (`in thread 'Fire #1', started at main.fire:40`), NULL: none */
    struct VmDgSeen* dgSeen;   /* Debug: the places of references to dead objects this strand reported (vm_dangle.c; each once per strand) */
} Vm;

/* A type argument of the VM: the runtime's TArg (its `display` is the text, `holds`/`adapt` stay NULL - the VM checks with its own vmFitsDeclared: it
 * cannot make a function per type argument) and what the VM knows about it. */
typedef struct VmTArg { TArg ta; const char* text; VmClass* cls; struct VmTArg* next; } VmTArg;

/* the debugger (vm_debug.c) */
struct VmDbg;
static void vmDbgStep(Vm* vm);
static bool vmDbgUnhandled(Value exception);
static void vmDbgFree(Vm* vm);
static void vmDbgSnapshot(Vm* vm);

/* the debug check for references that outlive their object (vm_dangle.c): OwnList.depth of a scope's own list (the global scope's: 0) */
#define VM_SCOPE_LIST FIRE_VM_SCOPE_LIST
static void vmDgNote(struct Vm* vm, Value x, Value holder, const char* field);
static void vmDgReset(void);
static void vmDgSeenFree(struct Vm* vm);

/* stack traces (vm_trace.c) */
static void vmTraceLocation(const VmChunk* c, uint32_t off, int32_t* src, int32_t* line);
#ifdef FIRE_TLS_STRUCT
/* (TinyCC has no thread-local storage: what the VM keeps per thread is in the runtime's structure of the thread - fire_rt.h VmTls) */
#define g_vmTls FIRE_TLV(g_vmTls)
#define g_vmCur g_vmTls.cur
#define g_vmCastElem g_vmTls.castElem
#define g_vmParamElem g_vmTls.paramElem
#define g_vmPkgNat g_vmTls.pkgNat
#define g_vmPkgDepth g_vmTls.pkgDepth
#define g_vmPkgBarrier g_vmTls.pkgBarrier
#define g_vmSbHitCap g_vmTls.sbHitCap
#define g_vmSbHitWhat g_vmTls.sbHitWhat
#define g_vmTraceNnats g_vmTls.traceNnats
#define g_vmTraceNats g_vmTls.traceNats
#endif
static void vmTraceNames(VmProgram* p);
static char* vmTraceThreadLine(Vm* vm, VmFrame* fr);

#endif
