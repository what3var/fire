/* native/forge/typechecker1.c - first part: the checker, reporting, assignability, the types of declarations, members and
 * methods, overloads (included by typechecker.c). */

#define TC_AssignCode "TC001"
#define TC_ArgumentCode "TC002"
#define TC_ReturnCode "TC003"
#define TC_UntypedCode "TC004"
#define TC_NoReturnTypeCode "TC005"
#define TC_UnitCode "TC006"
#define TC_UnitLossCode "TC007"
#define TC_UnknownMemberCode "TC008"
#define TC_AssignInConditionCode "TC009"
#define TC_SwitchMissingCode "TC010"
#define TC_NamedArgumentCode "TC011"
#define TC_AccessCode "TC012"
#define TC_ImpossibleCastCode "TC013"
#define TC_MissingOverrideCode "TC014"
#define TC_NothingToOverrideCode "TC015"
#define TC_InterfaceAccessorCode "TC016"
#define TC_RawUnitCode "TC017"
#define TC_SetterClaimCode "TC018"
#define TC_UntypedVarCode "TC019"
#define TC_LateVarTypeCode "TC020"
#define TC_WideIntCode "TC021"
#define TC_UndefinedCode "TC022"
#define TC_ImplicitCaptureCode "TC023"
#define TC_TakeIntoCopyCode "TC024"
#define TC_NeverMemberCode "TC025"
#define TC_FrozenWriteCode "TC026"
#define TC_FrozenFieldCode "TC027"
#define TC_WithWordCode "TC028"
#define TC_ChannelWordCode "TC029"
#define TC_ExpressionTreeCode "TC030"
#define TC_StoredTemporaryCode "TC031"
#define TC_ArrayToBufferCode "TC032"
#define TC_KindCode "TC033"
#define TC_TextConversionCode "TC034"
#define TC_BlockTakeLocalCode "TC035"
#define TC_StoredLocalCode "TC036"
#define TC_NumberTextCode "TC037"
#define TC_MethodRefCode "TC038"
#define TC_ThrowCode "TC039"
#define TC_CatchCode "TC040"
#define TC_ImplementationCode "TC041"
#define TC_TwinFieldCode "TC074"   /* a private field of the name of a private field of a base class (always a warning) */
#define TC_PatternVarCode "TC042"
#define TC_NeverEqualCode "TC043"
#define TC_UndefinedBranchCode "TC044"
#define TC_ExceptionInterfaceCode "TC049"
#define TC_CrossDimensionCode "TC053"
#define TC_LambdaReturnCode "TC054"
#define TC_LambdaCastTargetCode "TC055"
#define TC_OverloadLiteralCode "TC056"
#define TC_RefToActorCode "TC061"         /* a variable given by `ref` to an actor without `await`: the message runs when the variable may be gone (SPEC 5.4.2) */
#define TC_RefAwayCode "TC062"            /* the same where it is likely, not certain: a `ref` parameter of an actor's method, a reference to it, ... */
#define TC_WhereCode "E4013"   /* a type argument that does not satisfy the `where` conditions of its type parameter (from the resolver; the code stayed) */
#define TC_TypeArgsRequiredCode "TC045"   /* a generic class or interface named without its type arguments */
#define TC_GenericFormCode "TC046"        /* `generic X` where it cannot stand: X is not generic, `new generic X()`, a base class */
#define TC_ReadonlyVariableCode "E4051"
#define TC_ReadonlyWriteCode "E4052"
#define TC_ArrayKeepsCode "E4088"

static bool fcBufferMethodsHas(const char* name) {
    static const char* const kinds[] = { "Int8", "UInt8", "Int16", "UInt16", "Int32", "UInt32", "Int64", "Float16", "Float32", "Float64" };
    size_t i;
    if (fcStartsWith(name, "Read")) for (i = 0; i < sizeof kinds / sizeof kinds[0]; i++) if (streq0(name + 4, kinds[i])) return true;
    if (fcStartsWith(name, "Write")) for (i = 0; i < sizeof kinds / sizeof kinds[0]; i++) if (streq0(name + 5, kinds[i])) return true;
    return streq0(name, "Fill") || streq0(name, "CopyTo") || streq0(name, "Slice") || streq0(name, "IndexOf") || streq0(name, "Compare");
}

/* TypeRef.UnitDemand (for the resolver) */
static const char* fcUnitDemandOf(FcCtx* c, const FcTypeRef* t) {
    const char* req = fcTrRequiredUnit(t);
    const char* unit;
    if (!req) return NULL;
    unit = fcUnitDemandText(c, req);
    return streq0(t->baseName, "float") ? fcFmt(c, "#%s", unit) : unit;
}
/* ... for the elements of an array: `int a[] : any` demands "any" - without a demand its elements are numbers without a unit */
static const char* fcArrayUnitDemandOf(FcCtx* c, const FcTypeRef* t) {
    return t->unit != NULL && streq0(t->unit, "any") ? "any" : fcUnitDemandOf(c, t);
}

typedef enum FcMemberUse { MU_Read, MU_Write, MU_Call } FcMemberUse;
typedef struct FcKeptAt { const char* where; const char* store; const char* holder; } FcKeptAt;
typedef struct FcPendingTemp { int source; FcList* params; FcBlockStmt* body; FcList* baseArgs; FcList* argParams; FcList* args; const char* className; FcMethodDecl* method; } FcPendingTemp;
typedef struct FcPendingVar { FcDict* scope; const char* name; int line, source; } FcPendingVar;
/* (decl, map, args) of InterfaceChain / (decl, map) of Chain */
typedef struct FcChainEntry { void* decl; FcDict* map; FcList* args; } FcChainEntry;

/* NameOf asks for the same few names again and again (every step up a chain of base classes): what a written name with that many type arguments means under
 * the namespaces of its file. The classes and interfaces of a run do not change once it checks. */
typedef struct FcTcName { const char* written; const FcList* namespaces; int count; const char* name; } FcTcName;
#define TC_NAMES 4096   /* (a power of two) */
typedef struct FcTC {
    FcDict frozenSeen;    /* (FcTypeRef*: the frozen array types already reported) */
    FcCtx* c;
    FcDict* classes;              /* name -> ClassDecl* (ResolveResult.Classes) */
    FcDict interfaces;            /* name -> InterfaceDecl* */
    FcDict enumNames;             /* name -> flags (int) */
    FcDict enumDecls;             /* name -> EnumDecl* (the enum types of the resolver's references) */
    FcDict* refs;
    FcList* program;
    FcDict strictBySource;        /* "source" -> 1 strict / 2 lax */
    bool defaultStrict;
    int firstUserSource, reportFrom;
    FcList* diagnostics;
    FcList* scopes;               /* FcDict* name -> FcST* */
    FcClassDecl* cls;
    FcList* bodyTypeParams;
    FcList* bodyReceiverWhere;        /* what the method checked asks of the type parameters of its class (FcMethodDecl.receiverWhere) */
    FcDict* reportedWhere;            /* what CheckWhere has reported (an expression is typed more than once) */
    FcList* baseArgs;             /* the arguments of `: base(...)` of the constructor whose body is checked next (CheckBody checks them where its parameters are known) */
    int baseArgsLine;
    bool inLambda, inBoundLambda;
    int interpolationLine;   /* > 0: inside the expressions of an interpolated string of that line */
    FcDict* unusedCalls;     /* Expr* (set): the calls whose result nothing uses - a statement, `return f()` of a method that gives nothing (ReportNothingUsed) */
    FcDict* refNames;        /* the names of the methods with a `ref` parameter ("#new": a constructor has one); NULL: not made yet (NoteRefArgs) */
    int inUntil;             /* inside `await ... until ...`: the wait may end before the awaited call does (TC062) */
    FcDict* nothingReported; /* Expr* (set): the calls ReportNothingUsed has reported (an expression is typed more than once) */
    bool lambdaToTarget;          /* the lambda InferLambda gets next goes to a typed target (InferExpected): its untyped parameters take their types from it */
    bool anyArgsLoose;            /* the `any` parameters of the lambda type InferExpected gets next stand for values not known here (a probe's handler), not a declared `any`: a typed parameter takes them (checked when it is called) */
    FcExpr* methodRefFor;         /* the member expression (or bare name) InferExpected gives InferMember next, with the target type it goes to (a method reference, SPEC 4.2.2) */
    const FcST* methodRefTarget;
    const FcExpr* catchFor;       /* a `catch expr` that has a target, and its type: the operand is looked at for it (InferExpected, InferCatch) */
    const FcST* catchTarget;
    const FcExpr* literalFor;     /* an array literal a declaration of an array of lambdas asks for, and its element type: InferExpected */
    const FcST* literalElement;
    const FcStmt* exprReturn;     /* the `return` an expression lambda (`x => f(x)`) is written as: no return statement of the program (DECISIONS 21.12.2026 (7)) */
    bool returnInLambda;          /* the returns checked now are those of a lambda */
    bool returnPlain;             /* ... whose target writes the result as `int` or `float`, without a unit (FcST.plainResult) */
    const FcST* lambdaResult;     /* the result a lambda literal is checked against right now (CheckUnitAssignable: its unit is an error in lax mode too) */
    bool lambdaUndefined;         /* ... whose type is an `undefined lambda<...>`: it gives no value */
    bool methodRefTried;          /* InferMethodRef ran (the expression names a method), and the closeness of the method it chose (0: exactly the target's types) */
    int methodRefRank;
    bool inSelector;              /* the body of a selector lambda (`c => c.Twice`, SPEC 8.13): a method named there is no method reference */
    const FcST* thisType;
    const FcST* returnType;
    FcTypeRef* returnTypeRef;
    const char* returnWhat;
    int source;
    FcList* collectedReturns;
    struct FcTcName* names;       /* what NameOf found (TC_NAMES entries, by hash; NULL: not used yet) */
    FcDict interfaceClosures;
    FcDict derivedClasses;
    FcDict twins;                /* FcFieldDecl* -> the name it gets (TwinName): a private field of the name of a private field of a base class (NoteTwins) */
    FcList* twinUses;            /* const char**, const char*: the name in the tree of a use of one, and what it becomes (fcTypeCheckRun) */
    FcDict plainOperators;        /* "operator==|type" -> 1: no class that can be the object declares the operator (PlainComparison; absent or NULL: one does) */
    FcDict operatorClasses;       /* "operator==" -> FcList* of names: the classes that have it (OperatorClasses) */
    FcDict pendingVars;           /* "scope\x01name" -> FcPendingVar* */
    FcDict mixedJoins;            /* Expr* -> fc8 */
    FcDict unitMixes;             /* Expr* (`c ? 1m : 2s`, `a ?? 2s`) -> FcUnitMix*: two units that nothing converts into each other - an error unless the target takes any unit */
    FcDict anyUnitSites;          /* the Expr* whose target takes any unit (`any x`, `float x : any`, an argument for `any`) */
    FcDict undefinedConds;        /* the `c ? a : b` (Expr*) whose condition may be undefined */
    FcList* unitLits;             /* FcArrayLiteralExpr*: literals with elements in different units of one dimension (FcLitArray.unit) */
    FcDict placeholderTypes;      /* ConditionalTargetExpr* -> FcST* */
    FcDict reportedLambdas;
    FcDict* implicitCopies;
    FcDict notedCalls;
    FcDict callTargets;           /* Expr* -> MethodDecl* */
    FcList* pendingTemporaries;
    FcDict* methodClasses;
    FcDict storedFields;          /* BlockStmt* -> FcDict* (name -> FcKeptAt*, or &fcNoKept) */
    FcDict returnsFresh;          /* MethodDecl* -> 1 false / 2 true */
    bool inConstructor;
    FcExpr* declaredFor;
    const FcST* declaredTarget;
    int programIntWidth, programFloatWidth, programWordWidth;
    FcDict* classNotes;           /* the FcTypeNotes of classes and enums (TypeNoteOf), by kind and name */
    FcDict* nativeReturns;
    bool reflectionKnown, reflectionUsed;
    FcResolveResult* rr;          /* what the check leaves for the compiler (UnitChecks, LocalGuards, FixedCoercions, OverloadHints, ...) */
    FcList* localTypes;           /* FcDict* name -> TypeRef* by scope (like scopes) */
    FcWithExpr* mapWith;          /* the `with { ... }` behind the `map!T x` that is inferred now (mapping.c) */
    FcDict* treeTypes;            /* ExpressionTrees.Types while a tree is checked, NULL otherwise */
    FcDict* specializedClasses;   /* the classes with typed specializations (NoteReceiverTypeArgs), made on first use */
    /* the derivation of `defined` (Derive) */
    bool deriveDefined;
    FcDict calls;                 /* key -> FcCallInfo* */
    FcDict stringCalls;           /* key -> FcStrCalls* */
    FcDict returns;               /* MethodDecl* -> FcReturns* */
    FcList* retNotes;             /* FcRetNote*, NULL: not collecting */
    FcDict* plainParams;          /* name -> LambdaParam*, NULL */
    FcDict paramIds;              /* LambdaParam* -> "par:n" */
    FcDict unseenNames, unseenCtors, stringLiterals, baseClasses;
    FcDict exprTypes;             /* Expr* -> FcST* */
    FcDict elementWidths;         /* FcIndexExpr* -> int: an element of an array of a width (`int[8] a[]`: 8), which its type does not say (InferIndex; RefVariableType) */
    FcDict lambdaNumbers;         /* FcLambdaExpr* -> FcST* of a number with a known unit: what a lambda without a target gives (LiteralLambdaUnits) */
    FcDict numberTypes;           /* Expr* -> FcST* of a number, a char or a word (TYPING phase 3: the range a value certainly has, NumberRange) */
    FcDict tooLong;               /* a node -> FcTooLong*: the arrays and texts longer than one can be in this program (TooLong) */
    FcDict readonlyTypes;         /* FcST* -> FcReadonlyValue*: the type a `readonly` variable was declared with -> its number (KnownValue) */
    bool sizeOnly;                /* NumberRange is asked for the size of an array: the numbers of `readonly` variables and fields count */
    FcDict bigLiterals;           /* FcLiteralExpr* -> FcBigLiteral*: the decimal literals from 2^63 on (BigLiteral) */
    FcList* pins;                 /* FcVarPin*: the `var`s whose scope is still open (PinFinish) */
    FcLambdaParam* argParam;      /* CheckArguments: the parameter the argument being checked goes into (the warning for a defined array, TC059) */
    FcDict* paramBodies;          /* LambdaParam* -> the body of its method (FcStmt*), NULL until made (ParamArrayUse) */
    const char* relValueName;     /* the name of the value CheckClassAssignable asks TypeFitsAt about, for a hint (`copy!byte[] ints`) */
    const FcExpr* firstValueOf;   /* the initializer or default value being checked: what never fits is an error */
    bool intoField;               /* ... into a field (GuardParamArray) */
    bool intoParam;               /* CheckDynamicAssignable: the value goes into a parameter in its own body (`p = a`) */
    bool paramsStrict;            /* ParamDiffers: a type parameter of the code around is no other type */
    bool cutStore;                /* the store of a compound assignment (`b += x`): no cast is wanted, the run time checks that the sum fits the width (TYPING 4.2.1) */
    FcList* loopRanges;           /* FcLoopRange*: the counters of the `for` loops around (`for (var i = 0; i < n; i++)` - i is 0 or more in the body; NumberRange) */
    FcDict* fieldCands;           /* name -> FcList* of FieldDecl*, NULL until made */
    FcDict fieldOwner;            /* FieldDecl* -> class name */
    FcDict otherFieldNames, fieldBad, fieldNeeds;
    FcDict* tlProperties;         /* TC036: the names of the properties of the program */
    FcDict* tlStmtNodes;          /* TC036: statement -> FcNodes* (AllNodes with catches, not into lambdas), made once per statement */
    FcDict* tlBlockInner;         /* TC036: the statements of a block -> FcTLInner* (the names declared in it) */
    FcList* tlProgramTop;         /* TC036: the statements of the top level of the program being walked */
    const FcST* memberReceiver;   /* TC037: the type of the target of the last member InferMember saw (its class for a static one) */
    /* flow narrowing (SPEC 5.1): the types `x is of T` proved for local variables where the test succeeded, and the variables of patterns */
    FcList* narrows;              /* FcTcNarrow*, innermost last */
    FcDict* bodyAssigned;         /* the names assigned in the body of a method or a lambda: a global variable of them is never narrowed */
    FcList* lambdaNarrows;        /* the checks for undefined the lambda whose body comes next takes along (InferLambda, CheckBody) */
    const FcTypeRef* computedRef; /* the return type of the method marked [__Sum] being checked (NULL: none) */
    const FcTypeRef* averageRef;  /* ... of one marked [__Average] */
    bool bodySpecialized;         /* in a typed specialization (`Put<int>(..)`, SPEC 5.8.1): the type parameters of the class are the types it names */
    FcDict* sureAssigns;          /* the assignments to a local of a value that is certainly defined (FcAssignExpr) */
    FcDict* addressed;            /* the names `&n` was taken of in user sources: no check for undefined holds for them */
    bool refLoose;                /* (the choice of an overload for a lambda literal: a `ref` parameter without a type fits - LambdaRefFits) */
    /* the unit of the last value given to a `var` or an `any` (SPEC 5.8, FlowOf): kept in `narrows` as entries with `flow` */
    const FcAssignExpr* flowAssign;   /* the assignment that is a statement of its own: the unit of its value is known after it */
    FcDict* flowBlocked;          /* the names a thread or a `ref` parameter may assign too: nothing is kept for them */
    FcDict* flowGlobals;          /* ... the global variables the body of a `fire`, a `catch threads` or a `catch terminate` assigns */
    FcList* flowCatches;          /* FcDict*: the names the catches of the `try` around assign - `resume` comes back into its block */
    FcList* unitPlaces;           /* fcPutMethodTypeArgs: where the values are that say the unit of the type argument whose text is made (OpenUnitText) */
    const char* unitPath;         /* ... and what of them is looked at */
    bool unitOpen;                /* OpenUnitText was asked */
    int bindArg;                  /* Bind: the place of the argument being looked at, counted from the last one (0: none, its value says no unit) */
    char bindPath[256];           /* ... and what of it */
    FcDict* bindPlaces;           /* ... type parameter -> FcList* of char*: the values that say its unit */
    FcDict* fieldNames;           /* the names of the fields and properties of all classes (MayPassRefs) */
    FcDict* refMethods;           /* the names of the methods with a 'ref' parameter: a name passed to one may be assigned */
    FcExpr* negatedEquality;      /* TC043: the `a == b` of `!(a == b)` being inferred (CheckMayNeverEqual judges it as an `!=`) */
    /* the choice of an overload by full types (StaticScore, SPEC 5.4.3) */
    FcList* ovExprs;              /* the argument expressions of the call being chosen (NULL: not known - an operator) */
    FcExpr* ovExpr;               /* the expression of the argument StaticScore looks at (NULL: not known) */
    bool ovGuess;                 /* StaticScore: the argument fits as far as its static type says - what the run time needs (an element type, type arguments,
                                   * a lambda's types, a unit) is not known here, the value may turn out not to fit */
    bool ovAmbiguous;             /* PickOverload gave none because the best candidate was such a guess and another one fits too: the values decide */
    bool ovLitGuess;              /* StaticScore: a literal that carries no type of its own (`[]`, `[1, 2]` into `byte a[]`, `x => x`) takes the parameter's - no value says more at run time */
    FcList* ovExprsFor; FcList* ovExprsOf;   /* the argument types PickOverloadFor chose for last, and their expressions: NoOverloadFits of the same call looks at them too */
    FcDict* unchecked;            /* FcBlockStmt* -> FcSkipped*: the bodies left out (FcCtx.lastSourceOnly); NULL: every body is checked */
    FcDict* globalNames;          /* ... the names of the global variables: a body that names one is checked (it may give the variable its type) */
    int ovLiteralArg;             /* PickOverload gave none because such a literal fits two candidates alike: its argument (0-based), else -1 (TC056) */
} FcTC;
/* name in scope (the dictionary of scopes it was declared in) is of type; off: an assignment ended it; unbound: the variable of a pattern outside the
 * place where its test succeeded */
typedef struct FcTcNarrow { const char* name; FcDict* scope; const FcST* type; bool off; bool unbound; bool pattern;
    bool checked;   /* `n != undefined` proved it (type: the one it has, defined) - ends where a value not certainly defined is assigned */
    bool flow;      /* no narrowing: `type` is a number with the unit of the last value assigned (FlowOf) - ends where something else may have been assigned */
    bool undef;     /* no narrowing: the variable certainly holds `undefined` (KnownUndefined, TC073) - ends at any assignment to it */ } FcTcNarrow;
static const FcKeptAt fcNoKept = { NULL, NULL, NULL };
typedef struct FcSkipped { FcClassDecl* cls; FcStmt* member; int source; } FcSkipped;

#define TC_ (t->c)
static const char* TF(FcTC* t, const char* fmt, ...) {
    va_list ap;
    FcBuf b = {0};
    char small[512];
    int n;
    va_start(ap, fmt);
    n = vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n < (int)sizeof small) return fcStr(TC_, small);
    b.p = (char*)malloc((size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(b.p, (size_t)n + 1, fmt, ap);
    va_end(ap);
    b.len = (size_t)n; b.cap = (size_t)n + 1;
    return fcBufDone(TC_, &b);
}
/* (a generic class without type arguments is `generic List`: an object of it with whatever type arguments - DECISIONS Nachtrag 21.12.2026 (7)) */
static bool StIsGenericAny(FcTC* t, const FcST* s);
static bool StGenericHook(void* self, const FcST* s) { return StIsGenericAny((FcTC*)self, s); }
static const char* S_(FcTC* t, const FcST* s) {
    const char* text;
    if (s->kind == STK_Class && fcNumberClassShown(s->cls) != s->cls) return fcNumberClassShown(s->cls);   /* (`int.Parse`: the class __int) */
    stGenericHook = StGenericHook; stGenericSelf = t;
    text = stStr(TC_, s);
    stGenericHook = NULL; stGenericSelf = NULL;
    return text;
}

/* a type argument: a number with its width (`int[16]`) */
static const char* ArgS_(FcTC* t, const FcST* s) { return s->paramName != NULL && !s->da ? s->paramName : stArgWidth(TC_, s) || s->da || (stIsNumber(s) && s->anyUnit) ? stArgTextOf(TC_, s) : S_(t, s); }

/* ---- reporting ---- */
static bool Strict(FcTC* t) {
    int v = FC_VALI(fcDictGet(&t->strictBySource, fcFmt(TC_, "%d", t->source)));
    return v ? v == 1 : t->defaultStrict;
}
static void Report(FcTC* t, const char* code, const char* message, int line) {
    bool warningAlways;
    FcDiagnostic* d;
    if (t->source < t->reportFrom || (t->cls != NULL && fcStartsWith(t->cls->name, "__Map_"))) return;   /* (what mapping.c wrote: it has said what there is to say) */
    warningAlways = streq0(code, TC_UnitLossCode) || streq0(code, TC_AssignInConditionCode) || streq0(code, TC_SwitchMissingCode) || streq0(code, TC_SetterClaimCode)
        || streq0(code, TC_LateVarTypeCode) || streq0(code, TC_TakeIntoCopyCode) || streq0(code, TC_StoredTemporaryCode) || streq0(code, TC_ArrayToBufferCode)
        || streq0(code, TC_TextConversionCode) || streq0(code, TC_BlockTakeLocalCode) || streq0(code, TC_StoredLocalCode) || streq0(code, TC_NumberTextCode)
        || streq0(code, TC_NeverEqualCode) || streq0(code, TC_UndefinedBranchCode) || streq0(code, TC_CrossDimensionCode)
        || streq0(code, "TC058") || streq0(code, "TC059") || streq0(code, "TC072") || streq0(code, TC_RefAwayCode) || streq0(code, TC_TwinFieldCode);
    d = fcDiagAt(TC_, t->source, line, message, Strict(t) && !warningAlways ? FC_SEV_ERROR : FC_SEV_WARNING, code, NULL, 0);
    if (d->muted) return;   /* (`#nowarn`, settings.noWarn: docs/tools/warnings.md) */
    fcListAdd(TC_, t->diagnostics, d);
}
static void ReportError(FcTC* t, const char* code, const char* message, int line) {
    if (t->source >= t->reportFrom) fcListAdd(TC_, t->diagnostics, fcDiagAt(TC_, t->source, line, message, FC_SEV_ERROR, code, NULL, 0));
}

/* ---- the link check: a member that a source of one module uses on a class of another module, which the class does not have ----
 * The whole program is checked in one go, but the errors of the sources behind the program's own (the prelude, the packages, the libraries of the project) are
 * not reported: they were checked when they were built. That holds when the library and the one it uses are of the same build - not when a package of the
 * store is older (or newer) than the source that uses it: `this.Schematic.ReadOnly = x` of one module on a class of another, which has `readOnly` only. Such an
 * access was always an error at run time (MissingMemberException). So what the check would have reported is kept here when the class is of another module than
 * the source (what the type checker says: a fully known class or interface without the member, a method name or number of arguments it has not, a constructor
 * that takes other arguments - always an error, strict or lax); fcCheckLinks (linker.c) makes error E6003 of it. A source of the same module, an expression
 * tree, any and Reflect are not in it. */
typedef enum FcLinkWhat { LW_Read, LW_Write, LW_Method, LW_Arity, LW_Constructor } FcLinkWhat;
typedef struct FcLinkProblem {
    const char* userModule;      /* the module of the source that uses it */
    int source, line;            /* the first use: its source and its line (of the text after the preprocessor: fcDiagAt) */
    const char* cls;             /* the class or interface */
    const char* declModule;      /* the module it is declared in */
    FcLinkWhat what;
    const char* member;
    int argc;                    /* LW_Arity, LW_Constructor: the number of arguments of the use */
    const char* takes;           /* what the declaration takes ("1 or 2") */
} FcLinkProblem;
static const char* ModuleOfSource(const FcCtx* c, int source) {
    if (source == 0) return "core";
    if (!c->lineSources || source < 0 || source >= c->lineSourceTotal || !c->lineSources[source]) return NULL;
    return c->lineSources[source]->module;
}
static void LinkMiss(FcTC* t, const char* cls, FcLinkWhat what, const char* member, int argc, const char* takes, int line) {
    const FcStmt* decl;
    const char* userModule;
    const char* declModule;
    FcLinkProblem* p;
    int i;
    if (t->source >= t->reportFrom || t->treeTypes != NULL || cls == NULL) return;
    decl = (const FcStmt*)fcDictGet(t->classes, cls);
    if (!decl) decl = (const FcStmt*)fcDictGet(&t->interfaces, cls);
    if (!decl) return;
    userModule = ModuleOfSource(TC_, t->source);
    declModule = ModuleOfSource(TC_, decl->source);
    if (!userModule || !declModule || streq0(userModule, declModule)) return;
    if (!t->rr->linkProblems) t->rr->linkProblems = fcListNew(TC_);
    for (i = 0; i < t->rr->linkProblems->count; i++) {
        const FcLinkProblem* q = (const FcLinkProblem*)t->rr->linkProblems->items[i];
        if (streq0(q->userModule, userModule) && streq0(q->cls, cls) && streq0(q->member, member) && (q->what == LW_Arity || q->what == LW_Constructor) == (what == LW_Arity || what == LW_Constructor)) return;
    }
    p = (FcLinkProblem*)fcAlloc(TC_, sizeof *p);
    p->userModule = userModule; p->source = t->source; p->line = line; p->cls = cls; p->declModule = declModule;
    p->what = what; p->member = member; p->argc = argc; p->takes = takes;
    fcListAdd(TC_, t->rr->linkProblems, p);
}

static const FcST* Infer(FcTC* t, FcExpr* expr);
/* the value `e` goes where any unit is taken: so do the branches it is made of (CheckUnitMixes) */
typedef struct FcUnitMix { const char* text; int source, line; } FcUnitMix;
static void AnyUnitTaken(FcTC* t, FcExpr* e, bool taken) {
    if (e == NULL) return;
    if (e->kind == EK_ConditionalExpr) { AnyUnitTaken(t, ((FcConditionalExpr*)e)->then, taken); AnyUnitTaken(t, ((FcConditionalExpr*)e)->otherwise, taken); }
    else if (e->kind == EK_CatchExpr) AnyUnitTaken(t, ((FcCatchExpr*)e)->operand, taken);
    else if (e->kind == EK_BinaryExpr && ((FcBinaryExpr*)e)->op == BOP_Coalesce) { AnyUnitTaken(t, ((FcBinaryExpr*)e)->left, taken); AnyUnitTaken(t, ((FcBinaryExpr*)e)->right, taken); }
    else return;
    if (taken) fcSetAdd(&t->anyUnitSites, e); else fcDictRemove(&t->anyUnitSites, e);
}
static bool TakesAnyUnit(const FcST* target) { return target == NULL || stIsDynamic(target) || target->kind == STK_Object || target->kind == STK_Undefined || (stIsNumber(target) && target->anyUnit); }
/* a value whose target is not known here, or is `any` */
static const FcST* InferLoose(FcTC* t, FcExpr* e) { AnyUnitTaken(t, e, true); return Infer(t, e); }
static const FcST* InferExpected(FcTC* t, FcExpr* expr, const FcST* expected);
static void MarkUnusedCalls(FcTC* t, FcExpr* e);
static bool TypeFits(FcTC* t, const FcST* value, const FcST* target);
static const FcST* Declared(FcTC* t, const FcTypeRef* type, int arrayRanks, FcDict* map);
static const char* NameOf(FcTC* t, const FcTypeRef* baseRef);
static bool DerivesFrom(FcTC* t, const char* derived, const char* baseName);
static FcList* InterfaceClosure(FcTC* t, const char* name);
static bool IsInterface(FcTC* t, const char* name);
static FcList* Chain(FcTC* t, const FcST* receiver);
static FcList* InterfaceChain(FcTC* t, const FcST* receiver);
static const FcST* AsBase(FcTC* t, const FcST* value, const char* baseName);
static const char* PlainName(FcTC* t, const char* name) {
    return fcPlainName(TC_, fcNumberClassShown(name));
}

static void ReportOperator(FcTC* t, const char* text, int line);
static const char* OperandText(FcExpr* e);
static bool IsDynamicValue(const FcST* value);
static bool CheckDynamicAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr);
/* A value where a bool is wanted - a condition (`if`, `while`, `for`, `do`, `?:`; op NULL) or the operand of `!` (SPEC 5.4.3, 5.10.1; DECISIONS
 * Nachtrag 14.12.2026 (5) E): as at an operand of `&&`/`||`, a type the checker knows that is no bool is TC002, in lax mode too (the run time takes only
 * a bool there - ArgumentException); a value whose type is not known (`any`) is what a single method says of an `any` argument - lax a warning, strict
 * an error (TC001). A bool that may be undefined, `undefined` itself and a type parameter are fine. */
static void CheckBoolValue(FcTC* t, const FcST* type, FcExpr* expr, const char* op, int line) {
    const char* name;
    const char* hint;
    if (type->kind == STK_Bool || type->kind == STK_Undefined || type->typeParam != NULL) return;
    if (type->kind == STK_Dynamic) {
        if (IsDynamicValue(type)) CheckDynamicAssignable(t, type, ST_BOOL, line, op ? TF(t, "the operand of '%s'", op) : "a condition", TC_AssignCode, expr);
        return;
    }
    /* (the hints of `&&`/`||`: `!x` is the test that x is "empty", `x == 0`; a condition the test that it is not, `x != 0`) */
    name = OperandText(expr);
    switch (type->kind) {
        case STK_Int: case STK_Float: case STK_Word: case STK_Char: case STK_Enum: hint = TF(t, " - write '%s %s 0'", name, op ? "==" : "!="); break;
        case STK_String: hint = TF(t, " - write '%s %s \"\"'", name, op ? "==" : "!="); break;
        default: hint = TF(t, " - write '%s %s undefined'", name, op ? "==" : "!="); break;
    }
    if (op) ReportOperator(t, TF(t, "The built-in operator '%s' takes only a bool ('%s')%s", op, S_(t, type), hint), line);
    else ReportOperator(t, TF(t, "A condition must be a 'bool', not '%s'%s", S_(t, type), hint), line);
}
static const FcST* CheckCondition(FcTC* t, FcExpr* condition) {
    const FcST* type;
    if (condition->kind == EK_AssignExpr) {
        FcAssignExpr* assign = (FcAssignExpr*)condition;
        bool compound = fcCompoundOf(assign) != NULL;
        bool tryTake = assign->value->kind == EK_UnaryExpr && ((FcUnaryExpr*)assign->value)->op == UOP_TryTake;
        if (!compound && !tryTake && !assign->parenthesized)
            Report(t, TC_AssignInConditionCode, "An assignment as a condition - did you mean '=='? (write '((a = b))' if the assignment is meant)", condition->line);
    }
    type = Infer(t, condition);
    CheckBoolValue(t, type, condition, NULL, condition->line);
    return type;
}

static const char* UnitText(FcTC* t, const FcU* unit) { return fcUIsUnitless(unit) ? "unitless" : fcUText(TC_, unit); }
static bool CutsWide(FcTC* t, const FcST* value, const FcST* target) {
    return value->kind == STK_Int && target->kind == STK_Int && !target->raw && value->wide > target->wide && t->programIntWidth > 0 && t->programIntWidth < 64 && value->wide > t->programIntWidth;
}
static void CheckUnitAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, FcExpr* valueExpr);
static const char* DemandTextOf(FcTC* t, const FcU* unit);

/* TC037: a number (int, float, word, with a unit or without), a char or a bool given to a parameter of type 'string' - of a method, a constructor,
 * an operator, an indexer, the 'value' of a property's setter, a typed lambda, a default value. The run time makes it its text (DECISIONS D14) - at a
 * lambda also for a parameter without a type of its own, which takes it from the lambda's target (ContextParamType); a name or a key passed as a
 * number by mistake (`row[0]` for a 'string' indexer) is what it finds. Always a warning, in both modes. Nothing for
 * 'any' or an unknown type; a string, an enum or an object, and storage (a variable, a field, an element, a return value) are TC034 in strict mode. */
static const char* NumberTextKind(FcTC* t, const FcST* value) {
    if (value == NULL || stIsDynamic(value)) return NULL;
    switch (value->kind) {
        case STK_Int: case STK_Float: case STK_Word: return TF(t, "number ('%s')", S_(t, value));
        case STK_Char: return "char";
        case STK_Bool: return "bool";
        default: return NULL;
    }
}
static bool CheckNumberAsText(FcTC* t, const FcST* value, const FcST* target, const char* what, int line) {
    const char* kind;
    if (target == NULL || stIsDynamic(target) || target->kind != STK_String || !(kind = NumberTextKind(t, value))) return false;
    Report(t, TC_NumberTextCode, TF(t, "A %s is passed as text to %s, which is a 'string' - write '\"\" + x' (or 'x.ToString()') if the text is meant", kind, what), line);
    return true;
}

static bool CastPossible(FcTC* t, const char* from, const char* to);
static int RelVariance(FcTC* t, const char* cls, int k);
static bool CheckRawFormAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr);
/* A class or an interface of the program (not a type the checker does not know) */
static bool IsProgramClassOrInterface(FcTC* t, const char* name) { return name != NULL && (fcDictHas(t->classes, name) || IsInterface(t, name)); }
/* SPEC 5.8 "the raw form is the class with every type argument `any`" (DECISIONS Nachtrag 19.12.2026, option 1): an object of the raw form (`new List()`,
 * `new List<any>()`, a `new Dictionary<string, any>()` for its second type argument) does not go where a type argument is fixed (`List<int>`,
 * `Dictionary<string, int>`, `IEnumerable<int>`) - an error in both modes, like `List<string>` into `List<int>`. Known here when the value is a `new` (its type
 * arguments are the object's) or of a class that is not generic itself and derives from the target (`class Bag : List`: the type arguments its declaration
 * gives the base are those of every Bag); a variable, a parameter or a field declared `List` or `List<any>` may hold a `List<int>` - that is the check at
 * run time (D10). A type parameter on either side is the run time's too. true: reported. */
static bool CheckRawFormAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr) {
    FcClassDecl* own;
    const FcST* view;
    FcList* shown;
    bool fresh, fixedClass, same, conflict = false;
    int i;
    if (value->kind != STK_Class || target->kind != STK_Class || value->cls == NULL || target->cls == NULL || target->args == NULL || target->args->count == 0) return false;
    same = streq0(value->cls, target->cls);
    fresh = valueExpr != NULL && valueExpr->kind == EK_NewExpr;
    own = (FcClassDecl*)fcDictGet(t->classes, value->cls);
    fixedClass = !same && own != NULL && (own->typeParams == NULL || own->typeParams->count == 0);
    if (!fresh && !fixedClass) return false;
    /* (`List<int> b = new List()`: TC045 names the missing type arguments of the `new` - once is enough) */
    if (fresh && same && value->args == NULL && StIsGenericAny(t, value)) return true;
    if (!same && !DerivesFrom(t, value->cls, target->cls)) return false;
    if ((view = same ? value : AsBase(t, value, target->cls)) == NULL) return false;
    shown = fcListNew(TC_);
    for (i = 0; i < target->args->count; i++) {
        const FcST* want = (const FcST*)target->args->items[i];
        const FcST* have = view->args && i < view->args->count ? (const FcST*)view->args->items[i] : ST_DYNAMIC;
        fcListAdd(TC_, shown, (void*)have);
        if (stIsDynamic(want) || want->typeParam != NULL || !stIsDynamic(have) || have->typeParam != NULL) continue;
        /* (a type parameter declared `in T`: an `ISink<any>` takes every value, so it is an `ISink<int>` - the declared variance allows it; DECISIONS
         * Nachtrag 22.12.2026 (2), rule 3) */
        if (RelVariance(t, target->cls, i) == 2) continue;
        conflict = true;
    }
    if (!conflict) return false;
    {
        const char* is = S_(t, stClassOf(TC_, target->cls, shown));
        const char* article = strchr("AEIOU", PlainName(t, target->cls)[0]) ? "an" : "a";
        if (fresh && !fixedClass)
            ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s': %s makes %s %s%s, and an object keeps the type arguments it was made with - %s",
                S_(t, value), what, S_(t, target), value->args == NULL ? TF(t, "'new %s()'", PlainName(t, value->cls)) : TF(t, "'new %s()'", S_(t, value)),
                value->args == NULL ? "the raw form," : article, value->args == NULL ? TF(t, "%s %s", article, is) : is, same ? "" : " here",
                same ? TF(t, "write 'new %s()'", S_(t, target)) : TF(t, "give '%s' its type arguments", PlainName(t, value->cls))), line);
        else
            ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s': every '%s' is %s %s (the type arguments its class gives '%s') - give the base its type arguments (': %s')",
                S_(t, value), what, S_(t, target), PlainName(t, value->cls), article, is, PlainName(t, target->cls), S_(t, target)), line);
    }
    return true;
}
/* ---- TYPING 2: the one relation `A ≤ B` (P1) ----
 * TypeFits decides for every place a value goes to a declaration - a variable, a field, a property, an element, an argument, a return value, the
 * parameters and the result of a lambda (a literal, a method used as one), the result of an interface's method, an operator's argument - whether a
 * value of static type `v` may go where `w` is declared, without a cast; `why` (may be NULL) gets the reason when it may not (P7). What is not known
 * (`any`, a type parameter, `class` as a value) fits here: CheckDynamicAssignable says it, the run time checks it (P3). The rules:
 *  - type arguments are invariant (TYPING 3.1): `List<Dog>` is no `List<Animal>`, nested the same; `any` declared takes every type argument;
 *  - an interface's type parameter declared `out T` is covariant, `in T` contravariant (3.2) - also through the interfaces an interface extends and the
 *    interfaces a class implements, with the type arguments mapped (AsBase);
 *  - a lambda type is `<in P..., out R>` (3.3);
 *  - arrays are invariant (3.4), but an array is an `IEnumerable<out T>` and an `IReadOnlyList<out T>` of its element type, a string of `char` (4.8);
 *  - `class` takes an object, an array and a buffer - not a number, a char, a bool, a string, a lambda (2);
 *  - classes and interfaces go up, not down (SPEC 5.1): a downcast needs a cast.
 * Whether a single number fits without a cast NumberWhy says (4.2); the elements of containers of value types do not convert (ValueFits). */
enum { REL_VALUE, REL_ELEMENT, REL_ARG, REL_SAME /* (a lambda type that is a type argument: the same type) */ };
static const char* NumberText(FcTC* t, const FcST* x);
static int InterfaceVariance(FcTC* t, const char* name, int k);   /* (typechecker2.c) */
static bool TypeFitsAt(FcTC* t, const FcST* v, const FcST* w, int pos, int depth, const char** why);
static struct FcVarPin* PinLive(const FcST* type);
static bool SameTypeArg(FcTC* t, const FcST* a, const FcST* b, int depth, const char** why);
static bool RelNo(const char** why, const char* text) { if (why) *why = text; return false; }
/* In generic code: a type parameter of the code around beside another type - `List<T>` for a `List<int>`, `any[]` for a `T[]`. What `T` is only the run time
 * knows: a cast (`l!List<int>`) says it, and is checked there (DECISIONS "Lücken der Typisierung", 5). Asked where a value goes to a declaration
 * (paramsStrict); the choice of an overload, a cast itself and the like leave it open. */
static FcTypeParam* WhereParamOf(FcTC* t, const FcST* arg);
static bool ParamDiffers(FcTC* t, const FcST* a, const FcST* b) {
    bool pa, pb;
    if (!t->paramsStrict || a == NULL || b == NULL || a->silent || b->silent || (a->typeParam == NULL && b->typeParam == NULL)) return false;
    if (a->typeParam != NULL && b->typeParam != NULL && streq0(a->typeParam, b->typeParam)) return false;
    pa = a->typeParam != NULL && WhereParamOf(t, a) != NULL; pb = b->typeParam != NULL && WhereParamOf(t, b) != NULL;
    if (pa) return pb || (b->typeParam == NULL && (!stIsDynamic(b) || b->declaredAny) && b->kind != STK_Undefined);
    return pb && a->typeParam == NULL && (!stIsDynamic(a) || a->declaredAny) && a->kind != STK_Undefined;
}
static const char* ParamDiffersText(FcTC* t, const FcST* a, const FcST* b) {
    return TF(t, "what '%s' is only the run time knows", a->paramName != NULL ? a->paramName : b->paramName);
}
static bool RelOpen(const FcST* x) { return x == NULL || stIsDynamic(x) || x->typeParam != NULL || x->kind == STK_Undefined; }
/* `any` written as a type argument (`List<any>`): a type argument of its own - not a type that is not known here (a type parameter, a value of an error
 * already reported). DECISIONS Nachtrag 22.12.2026 (4): a `List<any>` takes only a `List<any>`; `generic List` is the list with whatever type arguments. */
static bool RelDeclaredAny(const FcST* x) { return x != NULL && stIsDynamic(x) && x->typeParam == NULL && !x->silent; }
static bool RelSameName(FcTC* t, const char* a, const char* b) { return streq0(a, b) || (a && b && streq0(PlainName(t, a), PlainName(t, b))); }
/* IEnumerable or IReadOnlyList: what an array, a buffer and a string are of - their element type (TYPING 4.8; IReadOnlyList with `Count` since DECISIONS
 * Nachtrag 21.12.2026) */
static bool IsEnumerableName(FcTC* t, const char* cls) { return cls != NULL && (streq0(PlainName(t, cls), "IEnumerable") || streq0(PlainName(t, cls), "IReadOnlyList")); }
/* the variance of the k-th type parameter of a class or an interface by its name (0 invariant, 1 `out`, 2 `in`) */
static int RelVariance(FcTC* t, const char* cls, int k) {
    int v = InterfaceVariance(t, cls, k);
    return v != 0 || cls == NULL ? v : InterfaceVariance(t, PlainName(t, cls), k);
}
/* single values and value types inside containers: a type argument is the same type (nothing converts inside a container, TYPING 4.1), a
 * value or an element of an array, a lambda's parameter or result as a value */
static bool IsValueOrText(const FcST* x) { return stIsValueKind(x) || x->kind == STK_String || x->kind == STK_Enum; }
/* the same value type inside a container: the kind (an enum by its name), a buffer's byte as a byte, the unit - none and `unitless` the same, `: any`
 * declared takes every unit; the width is not compared (an `int[8] a[]` is an `IEnumerable<int>`: a narrow number read as an `int` loses nothing) - a type
 * argument compares it, SameWidth */
static bool SameValueType(const FcST* v, const FcST* w) {
    bool vn, wn;
    if (v->kind != w->kind || v->raw != w->raw) return false;
    if (v->kind == STK_Enum) return streq0(v->cls, w->cls);
    if (v->kind != STK_Int && v->kind != STK_Float) return stEq(v, w);
    if (w->anyUnit) return true;
    vn = v->unit == NULL || fcUIsUnitless(v->unit);
    wn = w->unit == NULL || fcUIsUnitless(w->unit);
    if (vn || wn) return vn == wn;
    return fcUEquals(v->unit, w->unit) && v->unitIsDimension == w->unitIsDimension;
}
/* a type argument `int : any` is one of its own: a `List<int : any>` takes 5cm, a `List<int>` does not. (A unit that is not known here is something else: the
 * run time looks, fcTypeArgsUnproven) */
static bool AnyUnitDiffers(const FcST* a, const FcST* b) {
    return stIsNumber(a) && stIsNumber(b) && a->anyUnit != b->anyUnit;
}
/* a type argument inferred from a number whose unit is not known here: it may be any unit - checked where the object goes (fcTypeArgsUnproven; a parameter and
 * a field always are) */
static bool UnitOpen(const FcST* x) { return stIsNumber(x) && !x->raw && x->unit == NULL && !x->anyUnit; }
static bool OpenUnitFits(const FcST* a, const FcST* b) { return a->kind == b->kind && (UnitOpen(a) ? !b->raw : UnitOpen(b) && !a->raw) && !a->anyUnit && !b->anyUnit; }
/* an array inferred from a value (not written `int[]`, not a declared array: these have numbers without a unit) whose elements have a unit that is not known here */
static bool ArrayUnitOpen(const FcST* a) { return a->kind == STK_Array && !a->closedArray && !a->argBits && a->element != NULL && UnitOpen(a->element); }
/* two type arguments of the same width: a `List<int[16]>` is no `List<int>` - as a `List<byte>` is none; the run time tells them apart too (feature level 7) */
static bool SameWidth(FcTC* t, const FcST* a, const FcST* b) { return stArgWidth(TC_, a) == stArgWidth(TC_, b); }
/* two arrays inside a type argument, the width of their numbers: that of an `int[8][]` is no `int[]`'s (feature level 9); true where one is not known */
static int ArrayArgBits(FcTC* t, const FcST* a) { return a->argBits ? a->argBits : a->closedArray && a->element && stIsNumber(a->element) ? stArrayBits(TC_, a->element, a->elemBits) : 0; }
static bool SameArrayWidth(FcTC* t, const FcST* a, const FcST* b) {
    while (a->element && b->element && a->element->kind == STK_Array && b->element->kind == STK_Array) { a = a->element; b = b->element; }
    return !ArrayArgBits(t, a) || !ArrayArgBits(t, b) || ArrayArgBits(t, a) == ArrayArgBits(t, b);
}
static bool ValueFits(FcTC* t, const FcST* v, const FcST* w, int pos) {
    (void)t;
    /* (inside a container - a type argument, an element of an array, a parameter or the result of a lambda type - nothing converts: the same value type, TYPING 4.1;
     * a width of an int is not compared there - an array of a width is CheckArrayKeepsType's, E4088) */
    if (pos == REL_ARG && AnyUnitDiffers(v, w)) return false;
    if (pos == REL_ARG && OpenUnitFits(v, w)) return true;
    if (pos == REL_ARG || pos == REL_ELEMENT) return IsValueOrText(v) && IsValueOrText(w) ? SameValueType(v, w) : stEq(v, w);
    if (w->kind == STK_String) return true;
    if (v->kind == STK_Char && w->kind == STK_Int) return true;   /* (a char widens to an int - its code; NumberWhy: not into a narrower width, TYPING 4.5) */
    if (v->kind == STK_Int && w->kind == STK_Float) return true;
    if (w->kind == STK_Word) return v->kind == STK_Int || v->kind == STK_Word;
    if (v->kind == STK_Word) return w->kind == STK_Float || (w->kind == STK_Int && w->raw);
    if (v->kind == STK_Enum || w->kind == STK_Enum) return v->kind == w->kind && streq0(v->cls, w->cls);
    return v->kind == w->kind;
}
/* "'Dog' derives from 'Animal'" and the like, for a reason */
static const char* RelClassText(FcTC* t, const char* have, const char* want) {
    if (DerivesFrom(t, want, have))
        return TF(t, "a downcast: '%s' %s '%s'", PlainName(t, want), !IsInterface(t, have) ? "derives from" : IsInterface(t, want) ? "extends" : "implements", PlainName(t, have));
    return TF(t, "'%s' %s '%s'", PlainName(t, have), !IsInterface(t, want) ? "does not derive from" : IsInterface(t, have) ? "does not extend" : "does not implement", PlainName(t, want));
}
/* a reader's type that the value would fit: `IReadOnlyList<Animal>` / `IEnumerable<Animal>` for a `List<Animal>` target (the target as that interface) */
static const char* ReaderHint(FcTC* t, const FcST* v, const FcST* w) {
    const char* names[2] = { "IReadOnlyList", "IEnumerable" };
    const char* found[2] = { NULL, NULL };
    int i, n = 0;
    if (v->kind == STK_Array && w->kind == STK_Array && v->frozen != w->frozen) return "";   /* (FrozenDiffersText says it) */
    if (w->kind == STK_Array) {   /* (an array is an IReadOnlyList<T> and an IEnumerable<T> of its element type: 3.4) */
        for (i = 0; i < 2; i++) {
            FcList* args = fcListNew(TC_);
            const FcST* e;
            fcListAdd(TC_, args, (void*)w->element);
            e = stClassOf(TC_, names[i], args);
            if (fcDictHas(&t->interfaces, names[i]) && TypeFitsAt(t, v, e, REL_VALUE, 0, NULL)) found[n++] = S_(t, e);
        }
    } else {
        if (v->kind != STK_Class || w->kind != STK_Class || IsInterface(t, w->cls)) return "";
        for (i = 0; i < 2; i++) {
            const FcST* as;
            if (!fcDictHas(&t->interfaces, names[i]) || (as = AsBase(t, w, names[i])) == NULL || as->args == NULL) continue;
            if (TypeFitsAt(t, v, as, REL_VALUE, 0, NULL)) found[n++] = S_(t, as);
        }
    }
    if (n == 2) return TF(t, "; a reader takes an '%s' or an '%s'", found[0], found[1]);
    if (n == 1) return TF(t, "; a reader takes an '%s'", found[0]);
    return "";
}
/* the type arguments of `v` as the class or interface `w` (view: v as w) by the variance `w` declares */
static bool TypeArgsFit(FcTC* t, const FcST* view, const FcST* w, int depth, const char** why) {
    int i;
    for (i = 0; i < view->args->count && i < w->args->count; i++) {
        const FcST* a = (const FcST*)view->args->items[i];
        const FcST* b = (const FcST*)w->args->items[i];
        const char* inner = NULL;
        int variance = RelVariance(t, w->cls, i);
        bool ok = variance == 1 ? TypeFitsAt(t, a, b, REL_ARG, depth + 1, &inner)
                : variance == 2 ? TypeFitsAt(t, b, a, REL_ARG, depth + 1, &inner)
                : SameTypeArg(t, a, b, depth + 1, &inner);
        if (ok) continue;
        if (variance == 0 && RelDeclaredAny(b) && inner == NULL)
            return RelNo(why, TF(t, "its type argument '%s' is no 'any' - the type arguments of '%s' are invariant, a '%s' takes only a '%s'; 'generic %s' is a %s with whatever type arguments",
                ArgS_(t, a), PlainName(t, w->cls), S_(t, w), S_(t, w), PlainName(t, w->cls), PlainName(t, w->cls)));
        if (variance == 0)
            return RelNo(why, TF(t, "its type argument '%s' is no '%s' - the type arguments of '%s' are invariant%s", ArgS_(t, a), ArgS_(t, b), PlainName(t, w->cls),
                inner ? TF(t, " (%s)", inner) : ""));
        return RelNo(why, TF(t, "its type argument '%s' is no '%s' ('%s %s' of '%s'%s)", ArgS_(t, a), ArgS_(t, b), variance == 1 ? "out" : "in",
            ArgS_(t, variance == 1 ? b : a), PlainName(t, w->cls), inner ? TF(t, ": %s", inner) : ""));
    }
    return true;
}
/* `defined int` and `int` are two type arguments (one that is a type parameter: known at run time only - `T` and `defined T` of the same T are two) */
static bool DefinedArgDiffers(const FcST* a, const FcST* b) {
    return a->da != b->da && (!RelOpen(a) || a->typeParam != NULL) && (!RelOpen(b) || b->typeParam != NULL) && ((a->typeParam == NULL && b->typeParam == NULL) || streq0(a->typeParam, b->typeParam));
}
static bool LambdaResultUnitDiffers(const FcST* a, const FcST* b);
/* an invariant place (a type argument without a declared variance, the element of an array as an array's): the same type */
static bool SameTypeArg(FcTC* t, const FcST* a, const FcST* b, int depth, const char** why) {
    if (depth <= 32 && a != NULL && b != NULL && DefinedArgDiffers(a, b)) return RelNo(why, NULL);
    if (depth <= 32 && ParamDiffers(t, a, b)) return RelNo(why, ParamDiffersText(t, a, b));
    /* (`any` is the same type argument only as `any`: a `List<int>` is no `List<any>`, nor the other way) */
    if (depth <= 32 && RelDeclaredAny(a) != RelDeclaredAny(b) && !RelOpen(RelDeclaredAny(a) ? b : a))
        return RelNo(why, NULL);
    if (RelOpen(a) || RelOpen(b) || depth > 32) return true;
    if (a->kind == STK_Class && b->kind == STK_Class) {
        int i;
        if (!RelSameName(t, a->cls, b->cls)) return RelNo(why, NULL);   /* (the caller names the two) */
        /* (`generic List` beside `List<int>`: not the same type argument, at every depth - DECISIONS Nachtrag 22.12.2026 (2), rule 2: "generic List
         * in List<int> soll einen cast brauchen") */
        if ((a->args == NULL || a->args->count == 0) != (b->args == NULL || b->args->count == 0))
            return RelNo(why, TF(t, "'%s' is no '%s' - 'generic %s' is the type with whatever type arguments, a type of its own inside another type: a cast says which is meant",
                S_(t, a), S_(t, b), PlainName(t, b->cls)));
        if (a->args && b->args)
            for (i = 0; i < a->args->count && i < b->args->count; i++) {
                const char* inner = NULL;
                if (!SameTypeArg(t, (const FcST*)a->args->items[i], (const FcST*)b->args->items[i], depth + 1, &inner))
                    return RelNo(why, TF(t, "'%s' is no '%s' - the type arguments of '%s' are invariant%s", S_(t, a), S_(t, b), PlainName(t, b->cls), inner ? TF(t, " (%s)", inner) : ""));
            }
        return true;
    }
    if (a->kind == STK_Array && b->kind == STK_Array && a->frozen != b->frozen) return RelNo(why, TF(t, "'%s' is no '%s'", S_(t, a), S_(t, b)));
    if (a->kind == STK_Array && b->kind == STK_Array) {
        const char* inner = NULL;
        /* (a written `float[]` has numbers without a unit; one inferred from a value may have any: ArrayUnitOpen) */
        bool numbers = a->element && b->element && stIsNumber(a->element) && stIsNumber(b->element);
        if (SameArrayWidth(t, a, b) && (numbers ? (SameValueType(a->element, b->element) || ((ArrayUnitOpen(a) || ArrayUnitOpen(b)) && a->element->kind == b->element->kind && a->element->raw == b->element->raw)) && SameWidth(t, a->element, b->element) && !AnyUnitDiffers(a->element, b->element) && !DefinedArgDiffers(a->element, b->element)
                : SameTypeArg(t, a->element, b->element, depth + 1, &inner))) return true;
        return RelNo(why, TF(t, "'%s' is no '%s' - arrays are invariant%s", S_(t, a), S_(t, b), inner ? TF(t, " (%s)", inner) : ""));
    }
    if (a->kind == STK_Lambda && b->kind == STK_Lambda) {
        if (LambdaResultUnitDiffers(a, b)) return RelNo(why, TF(t, "'%s' is no '%s'", S_(t, a), S_(t, b)));
        if (stEq(a, b) || (TypeFitsAt(t, a, b, REL_SAME, depth + 1, NULL) && TypeFitsAt(t, b, a, REL_SAME, depth + 1, NULL))) return true;
        return RelNo(why, TF(t, "'%s' is no '%s'", S_(t, a), S_(t, b)));
    }
    /* (a number: no unit and `unitless` are the same type argument - the element type of an `int[]` bound to a type parameter, `Linq.From(ints)` into
     * a `Query<int>`, carries none) */
    if (IsValueOrText(a) && IsValueOrText(b)) return (SameValueType(a, b) || OpenUnitFits(a, b)) && SameWidth(t, a, b) && !AnyUnitDiffers(a, b) ? true : RelNo(why, NULL);
    return stEq(a, b) ? true : RelNo(why, NULL);
}
/* The unit in the result of a lambda type (DECISIONS Nachtrag 25.12.2026 (10)): `int:any` and `int:any length` take every result of theirs; one whose unit is
 * not known here - `int:any`, a dimension, `x => u!int` - goes where a unit is declared, the call checks it. Nothing converts between two units that are
 * known (`int:cm` is no `int:m`), as an `int` result is no `float` one. */
static bool LambdaResultUnitFits(const FcST* v, const FcST* w) {
    const FcST* have = v->ret;
    const FcST* want = w->ret;
    if (have == NULL || want == NULL || !stIsNumber(have) || !stIsNumber(want) || have->kind != want->kind || have->raw != want->raw) return false;
    if (have->anyUnit || want->anyUnit) return true;
    if (want->unit == NULL || fcUIsUnitless(want->unit)) return false;
    if (have->unit == NULL) return !v->plainResult;
    return (have->unitIsDimension || want->unitIsDimension) && fcUCompatible(have->unit, want->unit);
}
/* ... inside a container the same unit, or none on both sides; one that is not known here fits */
static bool LambdaResultUnitDiffers(const FcST* a, const FcST* b) {
    const FcST* x = a->ret;
    const FcST* y = b->ret;
    if (x == NULL || y == NULL || !stIsNumber(x) || !stIsNumber(y)) return false;
    return x->anyUnit != y->anyUnit && !(UnitOpen(x) && !a->plainResult) && !(UnitOpen(y) && !b->plainResult);
}
/* the element of an array where an array is declared: invariant - nothing converts inside, value types neither (ValueFits) */
static const char* FrozenDiffersText(FcTC* t, const FcST* v, const FcST* w);
static bool ArrayElementFits(FcTC* t, const FcST* ve, const FcST* we, int depth, const char** why) {
    /* (`any` is the same element type only as `any`: an `int[]` is no `any[]`, nor the other way - as a `List<int>` is no `List<any>`; DECISIONS Nachtrag
     * 22.12.2026 (2), rule 1) */
    if (depth <= 32 && ParamDiffers(t, ve, we)) return RelNo(why, ParamDiffersText(t, ve, we));
    if (depth <= 32 && RelDeclaredAny(ve) != RelDeclaredAny(we) && !RelOpen(RelDeclaredAny(ve) ? we : ve))
        return RelNo(why, "'any' is an element type of its own: an array of 'any' is one without an element type, and takes only such an array");
    if (RelOpen(ve) || RelOpen(we)) return true;
    if (ve->kind == STK_Array && we->kind == STK_Array && ve->frozen != we->frozen) return RelNo(why, FrozenDiffersText(t, ve, we));
    if (ve->kind == STK_Array && we->kind == STK_Array) return ArrayElementFits(t, ve->element, we->element, depth + 1, why);
    if (AnyUnitDiffers(ve, we) && !UnitOpen(ve)) return RelNo(why, NULL);   /* (an `int a[]` takes no 5cm: it is no `int a[] : any`, nor the other way) */
    if (IsValueOrText(ve) && IsValueOrText(we)) return ValueFits(t, ve, we, REL_ELEMENT) ? true : RelNo(why, NULL);
    return SameTypeArg(t, ve, we, depth + 1, why);
}
/* the elements of a frozen array: nobody stores into it, so a `frozen Circle[]` is a `frozen Shape[]` of frozen classes (docs/spec/FROZEN_ARRAYS.md 5) */
static bool FrozenElementFits(FcTC* t, const FcST* ve, const FcST* we, int depth, const char** why) {
    if (ve->kind == STK_Array && we->kind == STK_Array && ve->element && we->element) return FrozenElementFits(t, ve->element, we->element, depth + 1, why);
    if (depth <= 32 && ve->kind == STK_Class && we->kind == STK_Class) return TypeFitsAt(t, ve, we, REL_ELEMENT, depth + 1, why);
    return ArrayElementFits(t, ve, we, depth, why);
}
static const char* FrozenDiffersText(FcTC* t, const FcST* v, const FcST* w) {
    const char* n = t->relValueName ? t->relValueName : "x";
    return w->frozen ? TF(t, "the array can still change, a frozen one never does - write 'copy!%s %s' (a new array that is frozen)", S_(t, w), n)
        : TF(t, "a frozen array never changes, an '%s' can be written - write 'copy!%s %s' (a new array), or take an 'IReadOnlyList<...>' where it is only read", S_(t, w), S_(t, w), n);
}
/* A lambda's parameter of type `have` where its target passes `want` (lambda types are `<in P..., out R>`, TYPING 3.3): `want` fits `have`. A target that
 * passes `any` passes every value: only a parameter without a type, `any` or a type parameter takes it - a typed one (`int`, a class, `string`, `class`)
 * does not (DECISIONS Nachtrag 21.12.2026 (4): "Das sollten wir streng handhaben"; the run time: CheckLambdaTypes with `a`) */
static bool LambdaParamTakes(FcTC* t, const FcST* want, const FcST* have, int pos, int depth, const char** why) {
    if (!t->anyArgsLoose && want != NULL && have != NULL && stIsDynamic(want) && want->typeParam == NULL && !want->silent && !RelOpen(have))
        return RelNo(why, TF(t, "'any' passes every value, a parameter of type '%s' does not take them all: give it the type 'any' and narrow it inside, or declare the type it takes",
            S_(t, have)));
    return TypeFitsAt(t, want, have, pos, depth, why);
}
/* A `ref` parameter of a lambda beside that of its target: both read and write the variable of the caller, so the types are the same - as for a method's
 * `ref` parameter and the variable it gets (TC002) and for the implementation of an interface's method (TC041). `any` is a type of its own here too: a lambda
 * `(ref any x)` may store everything into the `int` of a `lambda<ref int>`. */
static bool LambdaRefFits(FcTC* t, const FcST* want, const FcST* have, int depth, const char** why) {
    bool wantAny = want == NULL || (stIsDynamic(want) && want->typeParam == NULL), haveAny = have == NULL || (stIsDynamic(have) && have->typeParam == NULL);
    if (t->refLoose && (wantAny || haveAny)) return true;
    if ((want && want->silent) || (have && have->silent)) return true;
    if (wantAny != haveAny && !(wantAny ? have : want)->typeParam) return RelNo(why, NULL);
    return SameTypeArg(t, have, want, depth, why);
}
static const char* LambdaRefText(FcTC* t, const FcST* lambda, int i) {
    return TF(t, "%s%s", ((lambda->refs >> i) & 1u) ? "ref " : "", S_(t, (const FcST*)lambda->params->items[i]));
}
static bool TypeFitsAt(FcTC* t, const FcST* v, const FcST* w, int pos, int depth, const char** why) {
    int i;
    if (v == NULL || w == NULL || depth > 32) return true;
    /* (a type argument `any` had where another one is wanted - an `IEnumerable<any>` is no `IEnumerable<int>`, and a `Sink<int>` no `ISink<any>` of an
     * `in T`: `any` fits only `any`, by the variance as everywhere; `any` wanted takes every type, as a value's does) */
    if (pos == REL_ARG && RelDeclaredAny(v) && !RelOpen(w)) return RelNo(why, NULL);
    if (pos == REL_ARG && !RelDeclaredAny(w) && ParamDiffers(t, v, w)) return RelNo(why, ParamDiffersText(t, v, w));
    if (pos == REL_ARG && w->da && DefinedArgDiffers(v, w)) return RelNo(why, NULL);   /* (a `defined int` is an int, not the other way) */
    if (stIsDynamic(v) || stIsDynamic(w) || v->kind == STK_Undefined || v->typeParam != NULL || w->typeParam != NULL) return true;
    if (v->kind == STK_Object && pos == REL_VALUE) return true;   /* (`class` as a value: like `any` - CheckDynamicAssignable, the run time) */
    if (pos == REL_ARG && (IsValueOrText(v) || IsValueOrText(w))) return ValueFits(t, v, w, REL_ARG) && SameWidth(t, v, w) ? true : RelNo(why, NULL);
    if (w->kind == STK_String) {
        if (pos == REL_VALUE || v->kind == STK_String) return true;   /* (a value becomes its text, D14; inside a container nothing converts) */
        if (IsValueOrText(v) || v->kind == STK_Class || v->kind == STK_Object || v->kind == STK_Array || v->kind == STK_Lambda) return ValueFits(t, v, w, pos);
    }
    if (w->kind == STK_Object) {
        if (v->kind == STK_Class || v->kind == STK_Object || v->kind == STK_Array) return true;
        return RelNo(why, TF(t, "'class' takes an object, an array or a buffer - %s is none", v->kind == STK_String ? "a string" : v->kind == STK_Lambda ? "a lambda"
            : TF(t, "a value of type '%s'", S_(t, v))));
    }
    if (v->kind == STK_Object) return RelNo(why, TF(t, "'class' is no '%s'", S_(t, w)));
    if (v->kind == STK_Array && w->kind == STK_Array && v->frozen != w->frozen) return RelNo(why, FrozenDiffersText(t, v, w));
    if (v->kind == STK_Array && w->kind == STK_Array) {
        const char* inner = NULL;
        if (v->frozen && v->element && w->element && FrozenElementFits(t, v->element, w->element, depth, NULL)) return pos != REL_ARG || SameArrayWidth(t, v, w) ? true : RelNo(why, NULL);
        if (pos == REL_ARG && v->element && w->element && !SameArrayWidth(t, v, w)) return RelNo(why, NULL);
        if (v->element == NULL || w->element == NULL || ArrayElementFits(t, v->element, w->element, depth, &inner)) return true;
        if ((IsValueOrText(v->element) || v->element->kind == STK_Word) && (IsValueOrText(w->element) || w->element->kind == STK_Word) && v->element->kind != STK_String && w->element->kind != STK_String
                && !streq0(NumberText(t, v->element), NumberText(t, w->element))) {   /* (the same number in another unit: the invariance below) */
            /* (TYPING 4.1, 4.10: no conversion inside a container - the typed copy converts) */
            const char* n = t->relValueName ? t->relValueName : "x";
            return RelNo(why, TF(t, "an array of '%s' is no array of '%s' - nothing is converted inside a container: write 'copy!%s %s' (a new %s, it throws for an element that does not fit) or 'copy$%s %s' (cuts the elements)",
                NumberText(t, v->element), NumberText(t, w->element), S_(t, w), n, w->element->raw ? "buffer" : "array", S_(t, w), n));
        }
        return RelNo(why, TF(t, "an array of '%s' is no array of '%s'%s - arrays are invariant: an array keeps the element type it was made with", ArgS_(t, v->element),
            ArgS_(t, w->element), inner && !(v->element->kind == STK_Class && w->element->kind == STK_Class) ? TF(t, " (%s)", inner)
            : v->element->kind == STK_Class && w->element->kind == STK_Class && !RelSameName(t, v->element->cls, w->element->cls) && !DerivesFrom(t, v->element->cls, w->element->cls)
                ? TF(t, " (%s)", RelClassText(t, v->element->cls, w->element->cls)) : ""));
    }
    if ((v->kind == STK_Array || v->kind == STK_String) && w->kind == STK_Class && IsEnumerableName(t, w->cls)) {
        /* (an array is an `IEnumerable<out T>` and an `IReadOnlyList<out T>` of its element type, a buffer of `byte`, a string of `char` - TYPING 4.8) */
        const FcST* e = v->kind == STK_String ? ST_CHAR : v->element;
        const FcST* want = w->args && w->args->count == 1 ? (const FcST*)w->args->items[0] : NULL;
        const char* inner = NULL;
        if (want == NULL || e == NULL || RelOpen(want) || RelOpen(e)) return true;
        if (want->da && want->kind == STK_Array && e->kind == STK_Array)
            return RelNo(why, TF(t, "the elements of an array of '%s' may be arrays with undefined elements, those of an '%s' are not: a 'List<%s>' is one", ArgS_(t, e), S_(t, w), ArgS_(t, want)));
        /* (read as the plain kind every width fits, as an enumeration of a width only an array of that width - fireEnumFitsTA; the width of a literal is open) */
        if (want->da && v->kind == STK_Array && e->nul != NUL_Defined && !(e->nul == NUL_Inferred && PinLive(e) != NULL) && !e->raw && e->kind != STK_Word)
            return RelNo(why, TF(t, "an array of '%s' may have undefined elements, an '%s' has none: a defined array ('defined %s a[]') is one", ArgS_(t, e), S_(t, w), ArgS_(t, e)));
        if (v->kind == STK_Array && v->closedArray) e = stElementArg(TC_, v);
        if (IsValueOrText(e) || IsValueOrText(want)) { if (IsValueOrText(e) && IsValueOrText(want) && SameValueType(e, want) && !(e->kind == STK_Int && t->programIntWidth > 0 && stArgWidth(TC_, e) > t->programIntWidth && !stArgWidth(TC_, want)) && (!stArgWidth(TC_, want) || !v->closedArray || SameWidth(t, e, want))) return true; }   /* (no conversion inside: a byte[] is no IEnumerable<int>, 4.1) */
        else if ((e->kind != STK_Array || want->kind != STK_Array || SameArrayWidth(t, e, want)) && TypeFitsAt(t, e, want, REL_ELEMENT, depth + 1, &inner)) return true;
        e = stOpenArray(TC_, e);   /* (the texts below: `int[8][]` with its width) */
        return RelNo(why, TF(t, "%s is an '%s<%s>', no '%s'%s", v->kind == STK_String ? "a string" : v->element && v->element->raw ? "a buffer" : TF(t, "an array of '%s'", ArgS_(t, e)),
            PlainName(t, w->cls), ArgS_(t, e), S_(t, w), inner ? TF(t, " (%s)", inner) : IsValueOrText(e) || IsValueOrText(want) ? " - no conversion inside a container" : ""));
    }
    if (v->kind == STK_Array && w->kind == STK_Class && v->element)   /* (an array implements no other interface) */
        return RelNo(why, TF(t, "%s is an 'IReadOnlyList<%s>' and a 'class', no '%s'", v->element->raw ? "a buffer" : TF(t, "an array of '%s'", S_(t, v->element)),
            S_(t, v->element), S_(t, w)));
    if (v->kind == STK_Array || w->kind == STK_Array || v->kind == STK_Lambda) {
        if (v->kind == STK_Lambda && w->kind == STK_Lambda) {
            if (v->paramCount >= 0 && w->paramCount >= 0 && v->paramCount != w->paramCount)
                return RelNo(why, TF(t, "the lambda takes %d parameter%s, the target %d", v->paramCount, v->paramCount == 1 ? "" : "s", w->paramCount));
            if (v->params && w->params && v->params->count == w->params->count)
                for (i = 0; i < v->params->count; i++) {
                    const FcST* vp = (const FcST*)v->params->items[i];
                    const FcST* wp = (const FcST*)w->params->items[i];
                    const char* inner = NULL;
                    if (i < 32 && (((v->refs | w->refs) >> i) & 1u)) {
                        if (((v->refs ^ w->refs) >> i) & 1u)
                            return RelNo(why, TF(t, "parameter %d is '%s', the target's '%s' - 'ref' stands on both sides or on none", i + 1, LambdaRefText(t, v, i), LambdaRefText(t, w, i)));
                        if (!LambdaRefFits(t, wp, vp, depth + 1, &inner))
                            return RelNo(why, TF(t, "parameter %d is '%s', the target's '%s' - a 'ref' parameter has the same type on both sides: the lambda reads and writes the variable%s",
                                i + 1, LambdaRefText(t, v, i), LambdaRefText(t, w, i), inner ? TF(t, " (%s)", inner) : ""));
                        continue;
                    }
                    if (!LambdaParamTakes(t, wp, vp, REL_ELEMENT, depth + 1, &inner))
                        return RelNo(why, TF(t, "parameter %d is '%s', the target's '%s' - a lambda takes at least what its target is called with (lambda types are '<in P..., out R>')%s",
                            i + 1, S_(t, vp), S_(t, wp), inner && !(vp->kind == STK_Class && wp->kind == STK_Class) ? TF(t, " (%s)", inner) : ""));
                }
            if (v->ret == NULL || w->ret == NULL || w->ret->kind == STK_Undefined) return true;
            {
                const char* inner = NULL;
                if (TypeFitsAt(t, v->ret, w->ret, REL_ELEMENT, depth + 1, &inner) || (pos != REL_SAME && LambdaResultUnitFits(v, w))) return true;
                return RelNo(why, TF(t, "the lambda gives '%s', the target '%s' - a lambda gives at most what its target gives (lambda types are '<in P..., out R>')%s",
                    S_(t, v->ret), S_(t, w->ret), inner && !(v->ret->kind == STK_Class && w->ret->kind == STK_Class) ? TF(t, " (%s)", inner) : ""));
            }
        }
        return false;
    }
    if (w->kind == STK_Lambda) return false;
    if (v->kind == STK_Class && w->kind == STK_Class) {
        const FcST* view;
        if (!RelSameName(t, v->cls, w->cls) && !DerivesFrom(t, v->cls, w->cls)) {
            if (IsProgramClassOrInterface(t, v->cls) && IsProgramClassOrInterface(t, w->cls)) return RelNo(why, RelClassText(t, v->cls, w->cls));
            return RelNo(why, NULL);
        }
        if (w->args == NULL) return true;
        view = RelSameName(t, v->cls, w->cls) ? v : AsBase(t, v, w->cls);
        if (view == NULL || view->args == NULL) return true;   /* (the raw form: CheckRawFormAssignable, the run time) */
        return TypeArgsFit(t, view, w, depth, why);
    }
    return ValueFits(t, v, w, pos) ? true : RelNo(why, NULL);
}
/* A value proven to be what a lambda declaration `target` takes - a lambda with its number of parameters whose parameters take the declared types (what
 * CheckLambdaSignature and CheckLambdaTypes check at run time), or undefined: the run-time check is left out ("Da wo es bewiesen ist, sparen wir uns
 * natürlich die prüfungen", DECISIONS Nachtrag 21.12.2026 (5)). A value from `any`, a lambda whose parameters are not known (`lambda`, default values)
 * is not proven. */
static bool LambdaProven(FcTC* t, const FcST* value, const FcST* target) {
    bool loose, fits;
    if (value == NULL || target == NULL || target->kind != STK_Lambda || !target->lambdaShape || target->selector) return false;
    if (value->kind == STK_Undefined) return true;
    if (value->kind != STK_Lambda || value->selector || value->paramCount < 0 || value->paramCount != target->paramCount) return false;
    if (target->params && target->params->count > 0 && (value->params == NULL || value->params->count != target->params->count)) return false;
    loose = t->anyArgsLoose;
    t->anyArgsLoose = false;
    t->paramsStrict = !t->bodySpecialized;
    fits = TypeFitsAt(t, value, target, REL_VALUE, 0, NULL);
    t->paramsStrict = false;
    t->anyArgsLoose = loose;
    return fits;
}
/* The lambda type the run time checks a store against, made from the static type when the declaration's own text is not at hand - a type argument
 * (`List<any lambda<int>>.Add(raw)`, `T` bound to a lambda type) or a parameter of a generic method whose type argument was found here (DECISIONS
 * Nachtrag 21.12.2026 (6), points 3 and 6). A parameter type that is not known in the code around (`any` not declared, a type parameter of another
 * class or method) is left unchecked (NULL), as for a lambda parameter without a type. */
static const char* TypeParamRef(FcTC* t, const char* name);
/* a parameter type of a lambda signature made here, with its `ref` (NULL and `ref`: a type that is not known, the marker) */
static FcTypeRef* SigParamRef(FcTC* t, FcTypeRef* p, bool byRef) {
    if (!byRef) return p;
    if (p == NULL) {
        p = (FcTypeRef*)fcAlloc(TC_, sizeof *p);
        p->baseName = FC_INFERRED_MARKER; p->bitWidth = FC_NULL_INT; p->namespaces = fcListNew(TC_);
    } else p = fcTrCopy(TC_, p);
    p->byRef = true;
    return p;
}
static const char* SigParamName(FcTC* t, const FcTypeRef* p) {
    const char* name = p && p->baseName && !fcTrIsInferred(p) ? p->baseName : "any";
    return p && p->byRef ? fcFmt(TC_, "ref %s", name) : name;
}
static FcTypeRef* StTypeRef(FcTC* t, const FcST* s, int depth) {
    FcTypeRef* r;
    int rank = 0;
    if (s == NULL || depth > 8) return NULL;
    r = (FcTypeRef*)fcAlloc(TC_, sizeof *r);
    while (s->kind == STK_Array && s->element) {
        if (s->frozen) r->frozen = -1; else r->plainRanks++;
        rank++; s = s->element;
    }
    if (!r->frozen) r->plainRanks = 0;
    r->bitWidth = FC_NULL_INT;
    r->namespaces = fcListNew(TC_);
    r->arrayRank = rank;
    switch (s->kind) {
        case STK_Int: case STK_Float:
            r->baseName = s->kind == STK_Int ? "int" : "float";
            /* (its unit counts at run time; one that is not known here: `:any`, the call checks) */
            if (depth > 0 && rank == 0) {
                if (s->unit == NULL) r->unit = "any";
                else if (s->unitIsDimension) r->unit = TF(t, "any %s", fcUText(TC_, s->unit));
                else if (!fcUIsUnitless(s->unit)) r->unit = fcUText(TC_, s->unit);
            }
            break;
        case STK_Bool: r->baseName = "bool"; break;
        case STK_Char: r->baseName = "char"; break;
        case STK_String: r->baseName = "string"; break;
        case STK_Word: r->baseName = "word"; break;
        case STK_Class: case STK_Enum: if (!s->cls) return NULL; r->baseName = s->cls; break;
        case STK_Lambda: {
            FcLambdaSignature* sig = (FcLambdaSignature*)fcAlloc(TC_, sizeof *sig);
            int i, n = s->params ? s->params->count : (s->paramCount > 0 ? s->paramCount : 0);
            sig->paramTypeNames = fcListNew(TC_); sig->paramTypes = fcListNew(TC_); sig->selectorKind = "member"; sig->namespaces = r->namespaces;
            for (i = 0; i < n; i++) {
                FcTypeRef* p = s->params ? StTypeRef(t, (const FcST*)s->params->items[i], depth + 1) : NULL;
                p = SigParamRef(t, p, i < 32 && ((s->refs >> i) & 1u));
                fcListAdd(TC_, sig->paramTypeNames, (void*)SigParamName(t, p));
                fcListAdd(TC_, sig->paramTypes, p);
            }
            r->baseName = "lambda";
            r->lambdaSignature = sig;
            break;
        }
        case STK_Dynamic:
            if (s->typeParam) { if (TypeParamRef(t, s->typeParam) == NULL) return NULL; r->baseName = s->typeParam; break; }
            /* (`any`, also a type argument found from a value of type `any`: the type checker passes every value there - `lambda<any>`) */
            if (s->silent) return NULL;
            r->baseName = "any";
            break;
        default: return NULL;
    }
    return r;
}
static const FcTypeRef* LambdaRefOf(FcTC* t, const FcST* target) {
    if (target->lambdaRef) return target->lambdaRef;
    if (target->kind != STK_Lambda || !target->lambdaShape || target->selector || target->paramCount < 0) return NULL;
    return StTypeRef(t, target, 0);
}
/* A store of `value` into the lambda declaration `target` (an assignment to a variable, a field, a property, a static field, an element; a `with` set): when
 * the value is not proven to fit, the compiler checks it as a declaration does (lambdaStores) - DECISIONS Nachtrag 21.12.2026 (5) */
static void NoteLambdaStoreAs(FcTC* t, FcExpr* valueExpr, const FcST* value, const FcST* target, bool ofCallee);
static void NoteLambdaStore(FcTC* t, FcExpr* valueExpr, const FcST* value, const FcST* target) { NoteLambdaStoreAs(t, valueExpr, value, target, false); }
/* (ofCallee: the parameter of a call - its type as written names the callee's type parameters, so the static type here is what is checked) */
static void NoteLambdaStoreAs(FcTC* t, FcExpr* valueExpr, const FcST* value, const FcST* target, bool ofCallee) {
    const FcTypeRef* ref;
    if (valueExpr == NULL || target == NULL || target->kind != STK_Lambda || !target->lambdaShape || target->selector) return;
    if (valueExpr->kind == EK_UnaryExpr && (((FcUnaryExpr*)valueExpr)->op == UOP_Take || ((FcUnaryExpr*)valueExpr)->op == UOP_TryTake)) return;
    if (LambdaProven(t, value, target) || (ref = ofCallee ? StTypeRef(t, target, 0) : LambdaRefOf(t, target)) == NULL) fcDictRemove(t->rr->lambdaStores, valueExpr);
    else fcDictPut(t->rr->lambdaStores, valueExpr, (void*)ref);
}
/* The initializer of a lambda declaration (a variable, a field): proven to fit, it is not checked at run time (provenLambdas) */
static void NoteLambdaInit(FcTC* t, FcExpr* valueExpr, const FcST* value, const FcST* target) {
    if (valueExpr == NULL) return;
    if (LambdaProven(t, value, target)) fcSetAdd(t->rr->provenLambdas, valueExpr);
    else fcDictRemove(t->rr->provenLambdas, valueExpr);
}
/* A ≤ B (TYPING 2): the one relation */
static bool TypeFits(FcTC* t, const FcST* value, const FcST* target) { return TypeFitsAt(t, value, target, REL_VALUE, 0, NULL); }

/* SPEC 5.1, TYPING 2/3: a value whose static type is known that does not fit - an error in both modes (the code of the place: TC001, TC002, TC003), with the
 * reason (P7). 'any' and 'class' stay dynamic (CheckDynamicAssignable). true: reported. */
static bool CheckClassAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr) {
    const char* why = NULL;
    const char* name = valueExpr && valueExpr->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)valueExpr)->name : "x";
    bool fits;
    if (CheckRawFormAssignable(t, value, target, line, what, code, valueExpr)) return true;
    t->relValueName = name;
    t->paramsStrict = !t->bodySpecialized;
    fits = TypeFitsAt(t, value, target, REL_VALUE, 0, &why);
    t->paramsStrict = false;
    t->relValueName = NULL;
    if (fits) return false;
    if (value->kind == STK_Class && target->kind == STK_Class && !RelSameName(t, value->cls, target->cls) && !DerivesFrom(t, value->cls, target->cls)) {
        if (!IsProgramClassOrInterface(t, value->cls) || !IsProgramClassOrInterface(t, target->cls)) return false;   /* (the plain message of CheckAssignableAt) */
        if (DerivesFrom(t, target->cls, value->cls))
            ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s' without a cast (a downcast: '%s' %s '%s') - write '%s!%s' where the value certainly is one",
                S_(t, value), what, S_(t, target), PlainName(t, target->cls), !IsInterface(t, value->cls) ? "derives from" : IsInterface(t, target->cls) ? "extends" : "implements",
                PlainName(t, value->cls), name, PlainName(t, target->cls)), line);
        else
            ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s': '%s' %s '%s'%s", S_(t, value), what, S_(t, target), PlainName(t, value->cls),
                !IsInterface(t, target->cls) ? "does not derive from" : IsInterface(t, value->cls) ? "does not extend" : "does not implement", PlainName(t, target->cls),
                CastPossible(t, value->cls, target->cls) ? TF(t, " - write '%s!%s' where the object certainly is one", name, PlainName(t, target->cls)) : ""), line);
        return true;
    }
    if (why == NULL) return false;   /* (no reason to give: the plain message of CheckAssignableAt) */
    if (TypeFitsAt(t, value, target, REL_VALUE, 0, NULL)) {   /* (only a type parameter of the code around stands against it: ParamDiffers) */
        ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s' without a cast: %s - write '%s!%s' (checked at run time)", S_(t, value), what, S_(t, target), why,
            name, S_(t, target)), line);
        return true;
    }
    ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s': %s%s", S_(t, value), what, S_(t, target), why, ReaderHint(t, value, target)), line);
    return true;
}

/* SPEC 8.4.2 "an array keeps its element type": an array of int, float, bool or char that has its element type already (it was made by `new int[n]`, or it is the
 * value of a variable, a field, a parameter or a call that declares one - not a literal, which says no type) goes only where the same element type is declared:
 * the same kind, the same width, the same unit. `int[8] w[] = new int[2]`, `float f[] = ints`, `int:cm c[] = plain` are errors (E4088) - at run time an
 * ArgumentException the same way, where the type of the array is not known here (`any`). The declaration does not retype it. true: reported. */
static int ElementBitsOf(FcTC* t, const FcST* element, int written) {
    int program = element->kind == STK_Int ? t->programIntWidth : element->kind == STK_Float ? t->programFloatWidth : 0;
    return written == program ? 0 : written;
}
static const char* ClosedElementText(FcTC* t, const FcST* element, int bits) {
    const char* base = element->kind == STK_Int ? "int" : element->kind == STK_Float ? "float" : element->kind == STK_Bool ? "bool" : element->kind == STK_Char ? "char" : S_(t, element);
    const char* text = bits != 0 ? TF(t, "%s[%d]", base, bits) : base;
    if (element->anyUnit) return TF(t, "%s:any", text);
    if (element->unit != NULL) text = TF(t, "%s:%s%s", text, element->unitIsDimension ? "any " : "", UnitText(t, element->unit));
    return text;
}
static bool CheckArrayKeepsType(FcTC* t, const FcST* value, const FcST* target, int line, const char* what) {
    const FcST* have = value;
    const FcST* want = target;
    const FcST* he;
    const FcST* we;
    int hb, wb;
    bool same;
    if (value->kind != STK_Array || target->kind != STK_Array || value->frozen != target->frozen) return false;
    while (have->element && have->element->kind == STK_Array && want->element && want->element->kind == STK_Array) { have = have->element; want = want->element; }
    if (!have->closedArray || have->element == NULL || want->element == NULL) return false;
    he = have->element; we = want->element;
    if (we->raw || we->typeParam != NULL) return false;
    if (!(we->kind == STK_Int || we->kind == STK_Float || we->kind == STK_Bool || we->kind == STK_Char || we->kind == STK_String || we->kind == STK_Class || we->kind == STK_Enum)) return false;
    if ((we->kind == STK_Int || we->kind == STK_Float || we->kind == STK_Bool || we->kind == STK_Char) && !want->closedArray && !want->argBits) return false;   /* (a type written another way: not known here) */
    hb = ElementBitsOf(t, he, have->elemBits);
    wb = ElementBitsOf(t, we, want->closedArray ? want->elemBits : want->argBits == ST_PlainBits ? 0 : want->argBits);
    same = he->kind == we->kind && hb == wb && he->anyUnit == we->anyUnit && (he->unit == NULL ? we->unit == NULL : we->unit != NULL && fcUEquals(he->unit, we->unit) && he->unitIsDimension == we->unitIsDimension);
    if (same) return false;
    if (we->kind == STK_Class || we->kind == STK_Enum) {   /* (the target is an array of objects or of an enum: the element kinds are two things - the plain text) */
        ReportError(t, TC_ArrayKeepsCode, TF(t, "Cannot assign a value of type '%s' to %s of type '%s': an array of %s cannot be stored where an array of %s is declared - an array keeps the element type it was made with",
            S_(t, value), what, S_(t, target), ClosedElementText(t, he, hb), S_(t, we)), line);
        return true;
    }
    ReportError(t, TC_ArrayKeepsCode, TF(t, "Cannot assign a value of type '%s' to %s of type '%s': an array of %s cannot be stored where an array of %s is declared - an array keeps the element type it was made with (a declaration does not retype it); make the array with the type it needs ('%s a[n]', not 'new %s[n]')",
        S_(t, value), what, S_(t, target), ClosedElementText(t, he, hb), ClosedElementText(t, we, wb), ClosedElementText(t, we, wb), he->kind == STK_Int ? "int" : he->kind == STK_Float ? "float" : he->kind == STK_Bool ? "bool" : "char"), line);
    return true;
}

/* SPEC 5.1 "A value of type any goes into a type with a cast": a value whose static type is 'any' - declared so (a variable, a parameter, a field, a
 * property, a method's result, an element of 'any[]' or of 'List<any>') or not known to the checker (an untyped parameter, the result of a method without
 * a return type, an element of a raw 'List', a 'var' of such a value, a member or a call of 'any', ...) - or 'class' goes into a declaration of a class,
 * an interface, an enum, an int, a float, a bool, a char, a word, a string or an array of one of them only with a cast (`a!Circle`, `a!int`, `a!string`,
 * `a!Circle[]`) or after a test that narrows it - TC001/TC002/TC003, a warning in lax mode and an error in strict mode. One rule for both: members of
 * 'any' are still looked up at run time. Not asked for: a lambda (there is no cast to a lambda type), 'any' and an array of 'any' or of a lambda, a value
 * of a type parameter, a number whose kind alone is open (int or float). true: reported. */
static bool CastWantedElement(const FcST* target) {
    switch (target->kind) {
        case STK_Class: case STK_Enum: return target->cls != NULL;
        case STK_Int: return true;   /* (a byte buffer too: `any` into `byte[]` is a cast, TYPING 2) */
        case STK_Float: case STK_Bool: case STK_Char: case STK_String: return true;
        case STK_Array: return target->element != NULL && CastWantedElement(target->element);
        default: return false;
    }
}
static bool CastWanted(FcTC* t, const FcST* target) {
    if (target->typeParam != NULL) return false;
    switch (target->kind) {
        case STK_Class: return target->cls != NULL;
        case STK_Int: case STK_Float: case STK_Bool: case STK_Char: case STK_Word: case STK_Enum: case STK_String: return true;
        case STK_Array: return target->element != NULL && CastWantedElement(target->element);
        /* (a lambda declaration: `x!lambda<int>` checks the number and the types of its parameters, as objects - DECISIONS Nachtrag 21.12.2026 (5)) */
        case STK_Lambda: return target->lambdaShape && !target->selector;
        default: return false;
    }
}
static const char* CastText(FcTC* t, const FcST* target) {
    if (target->paramName != NULL) return target->paramName;
    if (target->kind == STK_Array && target->frozen) return TF(t, "frozen %s", CastText(t, stThawed(TC_, target)));
    if (target->kind == STK_Array) return TF(t, "%s[]", CastText(t, target->element));
    if (target->kind == STK_Class || target->kind == STK_Enum) return PlainName(t, target->cls);
    if (target->kind == STK_Int && target->raw) return "byte";
    if (target->kind == STK_Lambda && target->lambdaShape) {   /* (`x!lambda<int, Dog>`: the parameter types - the cast has no return type) */
        FcBuf b = {0};
        int i;
        fcBufStr(&b, "lambda");
        if (target->params && target->params->count > 0) {
            fcBufChar(&b, '<');
            for (i = 0; i < target->params->count; i++) { if (i) fcBufStr(&b, ", "); fcBufStr(&b, S_(t, (const FcST*)target->params->items[i])); }
            fcBufChar(&b, '>');
        }
        return fcBufDone(TC_, &b);
    }
    return fcSKindLower[target->kind];
}
/* The type of a cast or a test in a hint: a class with type arguments whole - 'x!List<int>' and 'is of List<int> l' check them at run time
 * (DECISIONS Nachtrag 19.12.2026 (3), TYPING phase 1). */
static const char* CastTypeText(FcTC* t, const FcST* target) {
    FcBuf b = {0};
    int i;
    bool fixed = false;
    if (target->kind != STK_Class || !target->args || target->args->count == 0) return CastText(t, target);
    for (i = 0; i < target->args->count; i++) { const FcST* a = (const FcST*)target->args->items[i]; if (a && (a->kind != STK_Dynamic || RelDeclaredAny(a) || a->paramName != NULL)) fixed = true; }
    if (!fixed) return CastText(t, target);   /* (type arguments that are not known: the class alone) */
    fcBufStr(&b, PlainName(t, target->cls));
    fcBufChar(&b, '<');
    for (i = 0; i < target->args->count; i++) {
        const FcST* a = (const FcST*)target->args->items[i];
        if (i) fcBufStr(&b, ", ");
        fcBufStr(&b, a ? ArgS_(t, a) : "any");
    }
    fcBufChar(&b, '>');
    return fcBufDone(TC_, &b);
}
static bool StIsGenericAny(FcTC* t, const FcST* s) {
    FcClassDecl* cd;
    FcInterfaceDecl* id;
    if (s == NULL || s->kind != STK_Class || s->cls == NULL || s->args != NULL || s->typeParam != NULL) return false;
    if ((cd = (FcClassDecl*)fcDictGet(t->classes, s->cls)) != NULL) return cd->typeParams && cd->typeParams->count > 0;
    id = (FcInterfaceDecl*)fcDictGet(&t->interfaces, s->cls);
    return id && id->typeParams && id->typeParams->count > 0;
}
/* `generic List` into `List<int>` (DECISIONS Nachtrag 21.12.2026 (7), "Überall erlauben" with the behaviour of the question: like `any`): the value is a
 * List of whatever type arguments, the declaration fixes one - it goes there only with a cast ('x!List<int>', checked at run time) or after the test
 * ('is of List<int> l'); a warning in lax mode, an error in strict mode, as for `any`. A `new` and a class that fixes the base's type arguments are
 * CheckRawFormAssignable's (an error). true: reported. */
static bool CheckGenericAnyAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr) {
    const FcST* view;
    const char* name;
    const char* cast;
    bool fixed = false;
    int i;
    if (value->kind != STK_Class || target->kind != STK_Class || value->cls == NULL || target->cls == NULL || target->args == NULL || target->typeParam != NULL) return false;
    if (valueExpr != NULL && valueExpr->kind == EK_NewExpr) return false;
    if (!RelSameName(t, value->cls, target->cls) && !DerivesFrom(t, value->cls, target->cls)) return false;
    view = RelSameName(t, value->cls, target->cls) ? value : AsBase(t, value, target->cls);
    if (view == NULL || !StIsGenericAny(t, view) || !StIsGenericAny(t, value)) return false;
    for (i = 0; i < target->args->count; i++) { const FcST* a = (const FcST*)target->args->items[i]; if (a && ((!stIsDynamic(a) && a->typeParam == NULL) || RelDeclaredAny(a))) fixed = true; }   /* (`List<any>` fixes one too: `any`) */
    if (!fixed) return false;
    name = valueExpr && valueExpr->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)valueExpr)->name : "x";
    cast = CastTypeText(t, target);
    Report(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s' without a cast: a '%s' has whatever type arguments - write '%s!%s' where it certainly is one (the cast checks the type arguments), or test it: 'if (%s is of %s %s)'",
        S_(t, value), what, S_(t, target), S_(t, value), name, cast, name, cast, streq0(name, "l") ? "l2" : "l"), line);
    return true;
}
/* a value of type any for the rule: declared 'any' or not known (not a type parameter's, not a number of an open kind) */
static bool IsDynamicValue(const FcST* value) { return value->kind == STK_Dynamic && value->typeParam == NULL && !value->eitherNumber && !value->silent; }
/* `any u = 3; l.Add(u)`: the last value given to the variable is a number that fits (FlowOf) - nothing is open but its unit, and that is known too */
static const FcST* FlowOf(FcTC* t, const char* name);
static bool FlowNumberFits(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, FcExpr* valueExpr) {
    const FcST* known;
    if (valueExpr == NULL || valueExpr->kind != EK_IdentifierExpr || value->kind != STK_Dynamic || !stIsNumber(target) || target->raw || target->bits || target->typeParam != NULL) return false;
    known = FlowOf(t, ((FcIdentifierExpr*)valueExpr)->name);
    if (known == NULL || !stIsNumber(known) || known->wide || (known->kind == STK_Float && target->kind == STK_Int)) return false;
    CheckUnitAssignable(t, known, target, line, what, NULL);
    return true;
}
static bool CheckDynamicAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr) {
    const char* name;
    const char* cast;
    const char* of;
    /* (`class` as a value is checked like `any` wherever it goes but into `class` - TYPING 2; into a string it is no silent text any more) */
    if (CheckGenericAnyAssignable(t, value, target, line, what, code, valueExpr)) return true;
    if (t->intoParam && value->kind == STK_Dynamic && value->declaredAny && value->typeParam == NULL && !value->silent && (target->typeParam != NULL || (target->kind == STK_Array && target->element != NULL && target->element->typeParam != NULL) || CastWanted(t, target))) {
        name = valueExpr && valueExpr->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)valueExpr)->name : "x";
        ReportError(t, code, TF(t, "Cannot assign a value of type 'any' to the parameter %s of type '%s' without a cast: a parameter keeps its type - write '%s!%s' (checked at run time)",
            what, target->paramName != NULL ? target->paramName : S_(t, target), name, target->kind == STK_Lambda ? "lambda" : CastTypeText(t, target)), line);
        return true;
    }
    if (!(IsDynamicValue(value) || (value->kind == STK_Object && target->kind != STK_Object))) return false;
    if (!CastWanted(t, target) || FlowNumberFits(t, value, target, line, what, valueExpr)) return false;
    name = valueExpr && valueExpr->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)valueExpr)->name : "x";
    cast = CastText(t, target);
    if (StIsGenericAny(t, target)) {   /* (`generic List`: the cast `x!generic List`, the test `x is generic List l`) */
        char bound[3] = { 0, 0, 0 };
        const char* plain = PlainName(t, target->cls);
        const char* last = strrchr(plain, '.');
        bound[0] = (char)tolower((unsigned char)(last ? last[1] : plain[0]));
        if (streq0(bound, name)) bound[1] = '2';
        Report(t, code, TF(t, "Cannot assign %s to %s of type '%s' without a cast - write '%s!generic %s' where the value certainly is one (or test it: 'if (%s is generic %s %s)')",
            value->kind == STK_Dynamic && !value->declaredAny ? "a value whose type is not known here ('any')" : TF(t, "a value of type '%s'", S_(t, value)),
            what, S_(t, target), name, plain, name, plain, bound), line);
        return true;
    }
    of = value->kind == STK_Dynamic && !value->declaredAny ? "a value whose type is not known here ('any')" : TF(t, "a value of type '%s'", S_(t, value));
    if (target->kind == STK_Array) {
        Report(t, code, TF(t, "Cannot assign %s to %s of type '%s' without a cast - write '%s!%s' where the value certainly is one (the cast checks at run time that it is an array of '%s'%s)",
            of, what, S_(t, target), name, cast, CastText(t, target->element),
            target->element && (target->element->raw || target->element->kind == STK_Word) ? ", or an untyped array whose elements all fit" : ""), line);
        return true;
    }
    {
        /* (the name the pattern of the hint binds: the first letter of the type, another one than the value's) */
        const char* last = strrchr(cast, '.');
        char bound[3] = { 0, 0, 0 };
        bound[0] = (char)tolower((unsigned char)(last ? last[1] : cast[0]));
        if (streq0(bound, name)) bound[1] = '2';
        if (target->kind == STK_Int || target->kind == STK_Float || target->kind == STK_Char || target->kind == STK_Word)
            /* (a cast to a number or a char converts - 2.6!int is 3 -, it does not check: the test is the check) */
            Report(t, code, TF(t, "Cannot assign %s to %s of type '%s' without a cast - '%s!%s' converts it (%s), or test that it is one: 'if (%s is of %s %s)'",
                of, what, target->bits || target->raw ? NumberText(t, target) : S_(t, target), name, NumberText(t, target),   /* (a width: 'int[16]'; a unit: 'float : km/h') */
                target->kind == STK_Int ? (target->raw || target->bits ? "it throws if the value does not fit" : "2.6!int is 3, it throws if the value does not fit") : target->kind == STK_Float ? "an int becomes a float"
                    : target->kind == STK_Char ? "65!char is 'A'" : "it throws for a negative or too large value",
                name, cast, bound), line);
        else
            Report(t, code, TF(t, "Cannot assign %s to %s of type '%s' without a cast - write '%s!%s' where the value certainly is one (or test it: 'if (%s is of %s %s)')",
                of, what, S_(t, target), name, target->kind == STK_Lambda ? "lambda" : CastTypeText(t, target),   /* (`raw!lambda` takes the whole type from this declaration) */
                name, CastTypeText(t, target), bound), line);
    }
    return true;
}

/* ---- TYPING 4.2, 4.3, 4.5 (phase 3): a single number goes implicitly only where it certainly fits ----
 * A value widens implicitly (`byte`/`int[N]` into a wider int, `char` into an int, `int` into a `float`, a narrower `float[N]` into a wider float); everything
 * else is a cast - `x!T` checks (the ArgumentException when it does not fit), `x$T` cuts: a narrower width, `word` <-> `int` (only explicit, owner Q8), `word`
 * into a `byte` or a `float`, a wider int into a plain int of `#intwidth 32`. A value the compiler proves fits needs none: a literal in range, a mask
 * (`x & 0xFF`), a byte combined with a byte (`a # b`, `a | b`), `x % 256`, `x >> 8` of a 16-bit value, a cast to the width, `?:` of such values (NumberRange).
 * Inside a container nothing converts (ValueFits). The store of a compound assignment (`b += x`) and `++` want no cast: the run time checks them (cutStore). */
/* the range of the values of a type: false when it is no whole number (a char: its code 0..65535; a word: unsigned) */
static const FcU* fcLiteralUnit(FcTC* t, const FcValue* v);
static bool NumberTypeRange(FcTC* t, const FcST* x, double* lo, double* hi) {
    int bits;
    if (x == NULL) return false;
    if (x->kind == STK_Int) {
        if (x->raw) { *lo = 0; *hi = 255; return true; }
        bits = x->bits ? x->bits : x->wide ? x->wide : t->programIntWidth;
        if (bits <= 0 || bits > 64) bits = 64;
        *lo = -ldexp(1.0, bits - 1); *hi = ldexp(1.0, bits - 1) - 1;
        return true;
    }
    if (x->kind == STK_Word) { *lo = 0; *hi = ldexp(1.0, t->programWordWidth > 0 ? t->programWordWidth : 64) - 1; return true; }
    if (x->kind == STK_Char) { *lo = 0; *hi = 65535; return true; }
    return false;
}
/* the values an expression certainly has (whole numbers): by its literal, its operators and the types of its operands */
typedef struct FcLoopRange { const char* name; double lo, hi; } FcLoopRange;
static const FcBitWidths* BitWidthsOf(FcTC* t, const FcExpr* e) { return (const FcBitWidths*)fcDictGet(t->rr->bitWidths, e); }
/* the range of an operand of a bit operation that is taken by its raw `bits` (0: as it is), or cut to `cut` */
static void RawRange(bool known, int bits, int cut, double* lo, double* hi) {
    if (bits && !(known && *lo >= 0)) { *lo = 0; *hi = ldexp(1.0, bits) - 1; }
    if (cut && !(known && *lo >= -ldexp(1.0, cut - 1) && *hi < ldexp(1.0, cut - 1))) { *lo = -ldexp(1.0, cut - 1); *hi = ldexp(1.0, cut - 1) - 1; }
}
static bool KnownValue(FcTC* t, FcExpr* e, double* value);
static bool NumberRange(FcTC* t, FcExpr* e, double* lo, double* hi, int depth) {
    double a, b, c, d;
    const FcST* ty;
    if (e == NULL || depth > 24) return false;
    if ((e->kind == EK_LiteralExpr || e->kind == EK_UnaryExpr) && t->rr->bitPatterns != NULL) {
        const FcBitPattern* p = (const FcBitPattern*)fcDictGet(t->rr->bitPatterns, e);
        if (p != NULL) { *lo = *hi = (double)p->value; return true; }
    }
    if (t->sizeOnly && KnownValue(t, e, lo)) { *hi = *lo; return true; }
    switch (e->kind) {
        case EK_IdentifierExpr:
            if (t->loopRanges) {
                int k;
                for (k = t->loopRanges->count - 1; k >= 0; k--) {
                    const FcLoopRange* lr = (const FcLoopRange*)t->loopRanges->items[k];
                    if (streq0(lr->name, ((FcIdentifierExpr*)e)->name)) { *lo = lr->lo; *hi = lr->hi; return true; }
                }
            }
            break;
        case EK_LiteralExpr: {
            const FcValue* v = &((FcLiteralExpr*)e)->value;
            /* (a literal from 2^63 on is written with its 64 bits - `18446744073709551615`, `0xFFFFFFFFFFFFFFFF`: its value is the unsigned one; `-1` is a negation) */
            if (v->kind == VK_Int && v->i < 0) { *lo = *hi = (double)(uint64_t)v->i; return true; }
            if (v->kind == VK_Int || v->kind == VK_Char) { *lo = *hi = (double)v->i; return true; }
            return false;
        }
        case EK_UnaryExpr: {
            FcUnaryExpr* u = (FcUnaryExpr*)e;
            if (u->op == UOP_Negate && NumberRange(t, u->operand, &a, &b, depth + 1)) { *lo = -b; *hi = -a; return true; }
            if (u->op == UOP_BitNot && NumberRange(t, u->operand, &a, &b, depth + 1) && (ty = (const FcST*)fcDictGet(&t->numberTypes, e)) != NULL && ty->kind == STK_Int) {
                *lo = -b - 1; *hi = -a - 1; return true;
            }
            if (u->op == UOP_Trust) return NumberRange(t, u->operand, lo, hi, depth + 1);
            break;
        }
        case EK_BinaryExpr: {
            FcBinaryExpr* bx = (FcBinaryExpr*)e;
            bool l = NumberRange(t, bx->left, &a, &b, depth + 1), r = NumberRange(t, bx->right, &c, &d, depth + 1);
            const FcBitWidths* bw = t->rr->bitWidths != NULL ? BitWidthsOf(t, e) : NULL;
            if (bw != NULL) {
                if (bw->rawLeft | bw->cutLeft) { RawRange(l, bw->rawLeft, bw->cutLeft, &a, &b); l = true; }
                if (bw->rawRight | bw->cutRight) { RawRange(r, bw->rawRight, bw->cutRight, &c, &d); r = true; }
            }
            if (bx->op == BOP_ShiftRightLogical && l && r && a < 0 && c == d && c >= 1 && c < 64 && (ty = (const FcST*)fcDictGet(&t->numberTypes, bx->left)) != NULL && ty->kind == STK_Int) {
                int width = ty->raw ? 8 : ty->bits ? ty->bits : ty->wide ? ty->wide : t->programIntWidth > 0 ? t->programIntWidth : 64;   /* (the bits of the width, zeros above them) */
                *lo = 0; *hi = c >= width ? 0 : ldexp(1.0, width - (int)c) - 1;
                return true;
            }
            switch (bx->op) {
                case BOP_Coalesce:
                    if (!l || !r) return false;
                    *lo = a < c ? a : c; *hi = b > d ? b : d; return true;
                case BOP_BitAnd:
                    if (l && r && a >= 0 && c >= 0) { *lo = 0; *hi = b < d ? b : d; return true; }
                    if (r && c >= 0) { *lo = 0; *hi = d; return true; }
                    if (l && a >= 0) { *lo = 0; *hi = b; return true; }
                    break;
                case BOP_BitOr: case BOP_BitXor:
                    if (l && r && a >= 0 && c >= 0) {
                        double m = b > d ? b : d, p = 1;
                        while (p <= m) p *= 2;
                        *lo = 0; *hi = p - 1;
                        return true;
                    }
                    break;
                case BOP_Mod:
                    if (r && c == d && c != 0) {
                        double m = fabs(c) - 1;
                        if (l && a >= 0) { *lo = 0; *hi = b < m ? b : m; } else { *lo = -m; *hi = m; }
                        return true;
                    }
                    break;
                case BOP_ShiftRight: case BOP_ShiftRightLogical:
                    if (l && r && c == d && c >= 0 && c < 64 && (a >= 0 || bx->op == BOP_ShiftRight)) { *lo = floor(ldexp(a, -(int)c)); *hi = floor(ldexp(b, -(int)c)); return true; }
                    break;
                case BOP_Div:
                    if (l && r && c == d && c > 0) { *lo = a < 0 ? -floor(-a / c) : floor(a / c); *hi = b < 0 ? -floor(-b / c) : floor(b / c); return true; }
                    break;
                case BOP_Add: if (l && r) { *lo = a + c; *hi = b + d; return true; } break;
                case BOP_Sub: if (l && r) { *lo = a - d; *hi = b - c; return true; } break;
                case BOP_Mul:
                    if (l && r) {
                        double p1 = a * c, p2 = a * d, p3 = b * c, p4 = b * d;
                        *lo = fmin(fmin(p1, p2), fmin(p3, p4)); *hi = fmax(fmax(p1, p2), fmax(p3, p4));
                        return true;
                    }
                    break;
                case BOP_ShiftLeft:
                    if (bw != NULL && bw->cut && !(l && r && c == d && c >= 0 && c < 62 && a >= 0 && ldexp(b, (int)c) < ldexp(1.0, bw->cut - 1))) break;
                    if (l && r && c == d && c >= 0 && c < 62 && a >= 0) { *lo = ldexp(a, (int)c); *hi = ldexp(b, (int)c); return true; }
                    break;
                default: break;
            }
            break;
        }
        case EK_TypeCoerceExpr: {   /* (a cast to a width or a whole kind - `x!byte`, `x$int[8]`, `x!char`: the value fits it) */
            FcTypeCoerceExpr* tc = (FcTypeCoerceExpr*)e;
            if (tc->targetClass != NULL) break;
            if (t->sizeOnly && tc->targetTypeKeyword == TT_KwInt && !tc->isUnsigned && tc->width >= 32 && NumberRange(t, tc->operand, lo, hi, depth + 1) && *lo == *hi && fabs(*lo) < 2147483648.0) return true;   /* (`320!int[32] * 200`) */
            if (tc->targetTypeKeyword == TT_KwInt && tc->width > 0 && tc->width <= 64) {
                if (tc->isUnsigned) { *lo = 0; *hi = ldexp(1.0, tc->width) - 1; }
                else { *lo = -ldexp(1.0, tc->width - 1); *hi = ldexp(1.0, tc->width - 1) - 1; }
                return true;
            }
            if (tc->targetTypeKeyword == TT_KwChar) { *lo = 0; *hi = 65535; return true; }
            break;
        }
        case EK_CatchExpr: return NumberRange(t, ((FcCatchExpr*)e)->operand, lo, hi, depth + 1);
        case EK_ConditionalExpr: {
            FcConditionalExpr* ce = (FcConditionalExpr*)e;
            if (NumberRange(t, ce->then, &a, &b, depth + 1) && NumberRange(t, ce->otherwise, &c, &d, depth + 1)) { *lo = a < c ? a : c; *hi = b > d ? b : d; return true; }
            return false;
        }
        default: break;
    }
    return NumberTypeRange(t, (const FcST*)fcDictGet(&t->numberTypes, e), lo, hi);
}
static const char* NumberText(FcTC* t, const FcST* x) {
    if (x->kind == STK_Int && x->raw) return "byte";
    if ((x->kind == STK_Int || x->kind == STK_Float) && x->bits) return TF(t, "%s[%d]", x->kind == STK_Int ? "int" : "float", x->bits);
    if (x->kind == STK_Int && x->wide) return TF(t, "int[%d]", x->wide);
    return fcSKindLower[x->kind];
}
static const char* NumberRangeText(FcTC* t, const FcST* w) {
    double lo, hi;
    if (w->kind == STK_Int && NumberTypeRange(t, w, &lo, &hi)) return TF(t, " (%.0f to %.0f)", lo, hi);
    return "";
}
/* a float literal that a float of `bits` holds (TYPING 4.2: a literal in range) */
static bool FloatLiteralFits(FcExpr* e, int bits) {
    double v, max = bits == 32 ? 3.4028235677973366e38 : bits == 16 ? 65520.0 : bits == 8 ? 464.0 : HUGE_VAL;   /* (what rounds to the largest value fits: the run time, convertWidthChecked) */
    if (e == NULL) return false;
    if (e->kind == EK_UnaryExpr && ((FcUnaryExpr*)e)->op == UOP_Negate) return FloatLiteralFits(((FcUnaryExpr*)e)->operand, bits);
    if (e->kind != EK_LiteralExpr) return false;
    if (((FcLiteralExpr*)e)->value.kind == VK_Float) v = ((FcLiteralExpr*)e)->value.f;
    else if (((FcLiteralExpr*)e)->value.kind == VK_Int) v = (double)((FcLiteralExpr*)e)->value.i;
    else return false;
    return fabs(v) < max;
}
/* why a single number of type `v` (the expression `e`) does not go into `w` without a cast; NULL: it goes (or the rule is not about it) */
/* a literal number (`256`, `-1`): its text for a message ("256", "(-1)"); NULL: no literal */
static const char* LiteralNumberText(FcTC* t, FcExpr* e) {
    double lo, hi;
    bool neg = false;
    FcExpr* x = e;
    if (x != NULL && x->kind == EK_UnaryExpr && ((FcUnaryExpr*)x)->op == UOP_Negate) { neg = true; x = ((FcUnaryExpr*)x)->operand; }
    if (x == NULL || x->kind != EK_LiteralExpr || ((FcLiteralExpr*)x)->value.kind != VK_Int || !NumberRange(t, e, &lo, &hi, 0)) return NULL;
    {
        const FcValue* v = &((FcLiteralExpr*)x)->value;
        const char* unit = v->unitv != NULL && !fcUIsUnitless(v->unitv) ? fcUText(TC_, v->unitv) : "";
        return neg ? TF(t, "(-%llu%s)", (unsigned long long)v->i, unit) : TF(t, "%llu%s", (unsigned long long)v->i, unit);
    }
}
/* a literal that the narrower `int` of the program does not hold: its text for a message; NULL: it is none */
static const char* WideLiteralText(FcTC* t, FcExpr* e) {
    bool neg = e != NULL && e->kind == EK_UnaryExpr && ((FcUnaryExpr*)e)->op == UOP_Negate;
    FcExpr* x = neg ? ((FcUnaryExpr*)e)->operand : e;
    return x != NULL && x->kind == EK_LiteralExpr && fcLiteralIsWide(t->programIntWidth, &((FcLiteralExpr*)x)->value, neg) ? LiteralNumberText(t, e) : NULL;
}
/* ---- a hexadecimal or binary literal is a bit pattern (owner, 27.12.2026; SPEC 1.1a) ----
 * It fits an int of `bits` bits when its bits do - `0xFF202020` an `int[32]`, where it is a negative number. */
static void NoteBitPattern(FcTC* t, FcExpr* e, int64_t value, int bits) {
    int program = t->programIntWidth > 0 ? t->programIntWidth : 64, wide = bits > program ? bits : 0;
    fcDictPut(t->rr->bitPatterns, e, FC_NEW(TC_, FcBitPattern, .value = value, .wide = wide));
    if (t->rr->wideExprs) fcDictPut(t->rr->wideExprs, e, (void*)(intptr_t)(1 + wide));
}
static int64_t SignedBits(uint64_t v, int bits) { return bits >= 64 ? (int64_t)v : (int64_t)(v << (64 - bits)) >> (64 - bits); }
/* The bits a constant - a literal, `~0xFF` of one - has in `bits` bits; false: it is none, or it has more of them. *pattern: it is written in bits. */
static bool PatternBits(FcTC* t, const FcExpr* e, int bits, uint64_t* out, bool* pattern) {
    uint64_t mask = bits >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << bits) - 1;
    if (e->kind == EK_LiteralExpr) {
        const FcValue* v = &((const FcLiteralExpr*)e)->value;
        if (v->kind != VK_Int || !fcUIsUnitless(fcLiteralUnit(t, v))) return false;
        *pattern = !v->decimal; *out = (uint64_t)v->i;
        return !v->decimal ? *out <= mask : v->i >= 0 && *out <= mask >> 1;
    }
    if (e->kind == EK_UnaryExpr && ((const FcUnaryExpr*)e)->op == UOP_BitNot && PatternBits(t, ((const FcUnaryExpr*)e)->operand, bits, out, pattern)) { *out = ~*out & mask; return true; }
    if (e->kind == EK_UnaryExpr && ((const FcUnaryExpr*)e)->op == UOP_Negate && ((const FcUnaryExpr*)e)->operand->kind == EK_LiteralExpr
        && PatternBits(t, ((const FcUnaryExpr*)e)->operand, 64, out, pattern) && *out <= mask / 2 + 1) { *out = (0 - *out) & mask; *pattern = false; return true; }
    return false;
}
/* `e` goes into an int of `bits` bits as a pattern: a literal of so many bits, `c ? 0xFF000000 : 0xFFFFFFFF` of such (`stored`: a store - the other branch may be
 * any value that fits). What is another number there is noted. */
static bool TakesPattern(FcTC* t, FcExpr* e, int bits, bool stored) {
    uint64_t v;
    bool pattern = false;
    if (e == NULL || t->rr->bitPatterns == NULL) return false;
    switch (e->kind) {
        case EK_LiteralExpr: case EK_UnaryExpr: {
            int program = t->programIntWidth > 0 ? t->programIntWidth : 64;
            const FcExpr* x = e;
            uint64_t whole;
            if (!PatternBits(t, e, bits, &v, &pattern) || (stored && !pattern)) return false;
            while (x->kind == EK_UnaryExpr) x = ((const FcUnaryExpr*)x)->operand;
            /* (the number it is on its own, computed in 64 bits, is the same one: nothing to note - but a wider width a negative one keeps) */
            if (PatternBits(t, e, 64, &whole, &pattern) && (int64_t)whole == SignedBits(v, bits) && !(bits > program && (int64_t)whole < 0)
                && !(program < 64 && fcLiteralIsWide(program, &((const FcLiteralExpr*)x)->value, false))) { fcDictRemove(t->rr->bitPatterns, e); return true; }
            NoteBitPattern(t, e, SignedBits(v, bits), bits);
            return true;
        }
        case EK_CatchExpr: return TakesPattern(t, ((FcCatchExpr*)e)->operand, bits, stored);
        case EK_ConditionalExpr: case EK_BinaryExpr: {
            FcExpr* sides[2];
            int i, taken = 0;
            if (e->kind == EK_ConditionalExpr) { sides[0] = ((FcConditionalExpr*)e)->then; sides[1] = ((FcConditionalExpr*)e)->otherwise; }
            else if (((FcBinaryExpr*)e)->op == BOP_Coalesce && stored) { sides[0] = ((FcBinaryExpr*)e)->left; sides[1] = ((FcBinaryExpr*)e)->right; }
            else return false;
            for (i = 0; i < 2; i++) {
                double lo, hi;
                if (TakesPattern(t, sides[i], bits, stored)) taken++;
                else if (!stored || !NumberRange(t, sides[i], &lo, &hi, 0) || lo < -ldexp(1.0, bits - 1) || hi > ldexp(1.0, bits - 1) - 1) return false;
            }
            if (taken > 0 && t->rr->wideExprs) fcDictPut(t->rr->wideExprs, e, (void*)(intptr_t)(1 + (bits > t->programIntWidth ? bits : 0)));
            return taken > 0;
        }
        default: return false;
    }
}
static const char* NumberWhyIn(FcTC* t, const FcST* v, const FcST* w, FcExpr* e);
static FcLambdaParam* ParamOf(FcTC* t, const char* name);
static const FcVarDeclStmt* PlainVarOf(FcTC* t, const char* name);
/* a literal written in bits whose top bit is that of `bits` bits: as a number it is above the largest `int[bits]` (`0xFF202020` for 32) */
static bool TopBitPattern(const FcExpr* e, int bits) {
    const FcValue* v;
    if (e == NULL) return false;
    if (e->kind == EK_BinaryExpr) return TopBitPattern(((const FcBinaryExpr*)e)->left, bits) || TopBitPattern(((const FcBinaryExpr*)e)->right, bits);
    if (e->kind == EK_ConditionalExpr) return TopBitPattern(((const FcConditionalExpr*)e)->then, bits) || TopBitPattern(((const FcConditionalExpr*)e)->otherwise, bits);
    if (e->kind != EK_LiteralExpr) return false;
    v = &((const FcLiteralExpr*)e)->value;
    return v->kind == VK_Int && !v->decimal && bits < 64 && (uint64_t)v->i >> (bits - 1) == 1;
}
/* `n`, `this.n` is a plain `int` of the program - a variable, a parameter, a field or a property of this class - and only its declaration keeps it from being
 * an `int[bits]`: it is declared without a value, or with a literal that fits. Its name; NULL: not so. *first: the literal */
static const char* OnlyDeclaration(FcTC* t, const FcExpr* e, int bits, FcExpr** first) {
    const char* name;
    uint64_t v;
    bool pattern, found = false;
    int i;
    *first = NULL;
    if (e->kind == EK_IdentifierExpr) name = ((const FcIdentifierExpr*)e)->name;
    else if (e->kind == EK_MemberExpr && ((const FcMemberExpr*)e)->target->kind == EK_ThisExpr) name = ((const FcMemberExpr*)e)->name;
    else return NULL;
    for (i = t->scopes->count - 1; i >= 0 && !fcDictHas((FcDict*)t->scopes->items[i], name); i--) { }
    if (e->kind == EK_IdentifierExpr && i >= 0) {
        const FcLambdaParam* p = ParamOf(t, name);
        const FcVarDeclStmt* d = p == NULL ? PlainVarOf(t, name) : NULL;
        if (p != NULL ? p->type == NULL || p->byRef : d == NULL) return NULL;
        *first = p != NULL ? p->defaultValue : d->initializer;
        found = true;
    } else if (t->cls != NULL) {
        for (i = 0; i < t->cls->members->count && !found; i++) {
            const FcStmt* m = (const FcStmt*)t->cls->members->items[i];
            if (m->kind == SK_FieldDecl && streq0(((const FcFieldDecl*)m)->name, name)) { *first = ((const FcFieldDecl*)m)->initializer; found = true; }
            else if (m->kind == SK_PropertyDecl && streq0(((const FcPropertyDecl*)m)->name, name)) found = true;
        }
    }
    if (!found) return NULL;
    return *first == NULL || PatternBits(t, *first, bits, &v, &pattern) ? name : NULL;
}
static const char* NumberWhy(FcTC* t, const FcST* v, const FcST* w, FcExpr* e) {
    while (e != NULL && e->kind == EK_CatchExpr) e = ((FcCatchExpr*)e)->operand;
    return NumberWhyIn(t, v, w, e);
}
static const char* NumberWhyIn(FcTC* t, const FcST* v, const FcST* w, FcExpr* e) {
    const char* literal = LiteralNumberText(t, e);
    const char* name = e && e->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)e)->name : "x";
    double vlo, vhi, wlo, whi, lo, hi;
    if (v == NULL || w == NULL || RelOpen(v) || RelOpen(w) || !stIsValueKind(v) || !stIsValueKind(w)) return NULL;
    if (e != NULL && e->kind == EK_TypeCoerceExpr && ((FcTypeCoerceExpr*)e)->targetClass == NULL && ((FcTypeCoerceExpr*)e)->targetTypeKeyword < 0)
        return NULL;   /* (`x!`, `x$`: the type of the target - converted, checked or cut, there) */
    if (w->kind == STK_Word) {
        if (v->kind != STK_Int) return NULL;
        if (e != NULL && e->kind == EK_LiteralExpr && ((FcLiteralExpr*)e)->value.kind == VK_Int && ((FcLiteralExpr*)e)->value.i < 0) {
            fcDictPut(t->rr->wordLiterals, e, (void*)1);   /* (its 64 bits are the word - the store must not check it as the int -1) */
            return NULL;
        }
        if (NumberRange(t, e, &lo, &hi, 0) && NumberTypeRange(t, w, &wlo, &whi) && lo >= 0 && hi <= whi) return NULL;
        if (t->cutStore) return NULL;
        if (literal) return TF(t, "%s never fits a 'word'%s - write a value in range, or '%s$word' (its bits)", literal, NumberRangeText(t, w), literal);
        return TF(t, "an '%s' goes into a 'word' only by a cast (word <-> int is explicit; a literal that fits needs none) - write '%s!word' (throws for a negative or too large value) or '%s$word' (its bits)",
            NumberText(t, v), name, name);
    }
    if (v->kind == STK_Word) {
        if (w->kind == STK_Int)
            return TF(t, "a 'word' goes into %s '%s' only by a cast (word <-> int is explicit) - write '%s!%s' (throws if it does not fit) or '%s$%s' (%s)",
                w->raw ? "a" : "an", NumberText(t, w), name, NumberText(t, w), name, NumberText(t, w), w->raw || w->bits ? "cuts it" : "the same bits");
        if (w->kind == STK_Float) return TF(t, "a 'word' goes into a '%s' only by a cast - write '%s!%s'", NumberText(t, w), name, NumberText(t, w));
        return NULL;
    }
    if (v->kind == STK_Float && w->kind == STK_Int)
        return TF(t, "a float goes into %s '%s' only by a cast - write '%s!%s' (rounds, throws out of range) or '%s$%s' (drops the fraction)", w->raw ? "a" : "an", NumberText(t, w),
            name, NumberText(t, w), name, NumberText(t, w));
    if ((v->kind == STK_Int || v->kind == STK_Char) && w->kind == STK_Int) {
        if (!NumberTypeRange(t, v, &vlo, &vhi) || !NumberTypeRange(t, w, &wlo, &whi)) return NULL;
        if (vlo >= wlo && vhi <= whi) return NULL;
        if (NumberRange(t, e, &lo, &hi, 0) && lo >= wlo && hi <= whi) return NULL;
        if (v->kind == STK_Int && !w->raw && TakesPattern(t, e, w->bits ? w->bits : w->wide ? w->wide : t->programIntWidth > 0 ? t->programIntWidth : 64, true)) return NULL;
        if (t->cutStore) return NULL;
        if (literal && !w->raw && e->kind == EK_LiteralExpr) {   /* (written in bits: it has too many) */
            const FcValue* lit = &((FcLiteralExpr*)e)->value;
            int holds = w->bits ? w->bits : w->wide ? w->wide : t->programIntWidth > 0 ? t->programIntWidth : 64, has = 64;
            const char* bits = TF(t, "0x%" PRIX64, (uint64_t)lit->i);
            while (has > 0 && !((uint64_t)lit->i >> (has - 1) & 1)) has--;
            if (!lit->decimal && has > holds) return TF(t, "%s has %d bits, %s holds %d - write '%s$%s' (cuts it)%s", bits, has,
                !w->bits && t->programIntWidth < 64 ? "the 'int' of this program" : TF(t, "an '%s'", NumberText(t, w)), holds, bits, NumberText(t, w),
                !w->bits && t->programIntWidth < 64 ? ", or declare 'int[64]'" : "");
        }
        if (literal && w->kind == STK_Int && !w->raw && !w->bits && t->programIntWidth < 64)
            return TF(t, "%s never fits the 'int' of this program%s - declare 'int[64]', or write '%s$int' (cuts it)", literal, NumberRangeText(t, w), literal);
        if (literal) return TF(t, "%s never fits %s '%s'%s - write a value in range, or '%s$%s' (cuts it)", literal, w->raw ? "a" : "an", NumberText(t, w), NumberRangeText(t, w),
            literal, NumberText(t, w));
        if (v->kind == STK_Int && w->kind == STK_Int && !w->raw && !w->bits && v->wide && t->programIntWidth < 64)
            return TF(t, "an '%s' is not proven to fit a plain 'int' of %d bits in this program - declare 'int[%d]', or write '%s!int' (throws if it does not fit) or '%s$int' (cuts it)",
                NumberText(t, v), t->programIntWidth, v->wide, name, name);
        if (v->kind == STK_Int && !v->raw && !v->bits && !v->wide && w->kind == STK_Int && !w->raw && w->bits && e != NULL) {
            FcExpr* first;
            FcExpr* plain = e->kind == EK_UnaryExpr && ((FcUnaryExpr*)e)->op == UOP_Trust ? ((FcUnaryExpr*)e)->operand : e;   /* (`trust c`: the same declaration) */
            const char* declared = OnlyDeclaration(t, plain, w->bits, &first);
            const char* to = NumberText(t, w);
            if (declared != NULL) name = plain->kind == EK_MemberExpr ? TF(t, "this.%s", declared) : declared;
            /* (a pattern with the top bit is a number above the range: `!` would throw for it) */
            if (declared && TopBitPattern(first, w->bits))
                return TF(t, "an 'int' is not proven to fit an '%s'%s: 0x%" PRIX64 " is the number %llu in an 'int' - declare '%s %s', or write '%s$%s' (its low %d bits)", to,
                    NumberRangeText(t, w), (uint64_t)((const FcLiteralExpr*)first)->value.i, (unsigned long long)((const FcLiteralExpr*)first)->value.i, to, declared, name, to, w->bits);
            if (declared)
                return TF(t, "an 'int' is not proven to fit an '%s'%s - declare '%s %s', or write '%s$%s' (cuts it) or '%s!%s' (throws if it does not fit)", to, NumberRangeText(t, w),
                    to, declared, name, to, name, to);
            if (TopBitPattern(e, w->bits))
                return TF(t, "an 'int' is not proven to fit an '%s'%s - write '(...)$%s' (its low %d bits)", to, NumberRangeText(t, w), to, w->bits);
        }
        return TF(t, "%s '%s' is not proven to fit %s '%s'%s - write '%s!%s' (throws if it does not fit) or '%s$%s' (cuts it)", v->kind == STK_Char ? "a" : "an", NumberText(t, v),
            w->raw ? "a" : "an", NumberText(t, w), NumberRangeText(t, w), name, NumberText(t, w), name, NumberText(t, w));
    }
    if (v->kind == STK_Float && w->kind == STK_Float && w->bits) {
        int vb = v->bits ? v->bits : t->programFloatWidth;
        if (vb <= w->bits || FloatLiteralFits(e, w->bits) || t->cutStore) return NULL;
        if (e != NULL && e->kind == EK_TypeCoerceExpr && ((FcTypeCoerceExpr*)e)->targetTypeKeyword == TT_KwFloat && ((FcTypeCoerceExpr*)e)->width > 0
                && ((FcTypeCoerceExpr*)e)->width <= w->bits) return NULL;   /* (`x!float[16]`, `x$float[16]`: already of that width - the type keeps no float width) */
        {
            FcExpr* x = e != NULL && e->kind == EK_UnaryExpr && ((FcUnaryExpr*)e)->op == UOP_Negate ? ((FcUnaryExpr*)e)->operand : e;
            if (x != NULL && x->kind == EK_LiteralExpr && ((FcLiteralExpr*)x)->value.kind == VK_Float)
                return TF(t, "%g never fits a '%s' (its largest value is %g) - write a value in range, or 'x$%s' (%s)", ((FcLiteralExpr*)x)->value.f, NumberText(t, w),
                    w->bits == 32 ? 3.4028234663852886e38 : w->bits == 16 ? 65504.0 : 448.0, NumberText(t, w), w->bits == 8 ? "saturates" : "infinity");
        }
        return TF(t, "a '%s' is not proven to fit a '%s' - write '%s!%s' (throws out of its range) or '%s$%s' (rounds; out of range %s)", NumberText(t, v), NumberText(t, w),
            name, NumberText(t, w), name, NumberText(t, w), w->bits == 8 ? "it saturates" : "it is infinity");
    }
    return NULL;
}
/* the error of a single number that does not go into the target without a cast (TYPING 4.2). true: reported */
static bool CheckNumberAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr) {
    const char* why = NumberWhy(t, value, target, valueExpr);
    if (why == NULL) return false;
    ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s': %s", NumberText(t, value), what, NumberText(t, target), why), line);
    return true;
}
/* an element of an array of a width (`int[8] a[]`, `float[32] f[]`): the element type alone does not carry the width */
static void CheckWidthElementStore(FcTC* t, const FcST* array, const FcST* value, FcExpr* valueExpr, int line) {
    FcST* w;
    if (array == NULL || array->kind != STK_Array || !array->closedArray || array->elemBits == 0 || array->element == NULL) return;
    if (!(array->element->kind == STK_Int || array->element->kind == STK_Float) || array->element->bits) return;
    if (RelOpen(value) || !stIsValueKind(value) || IsDynamicValue(value)) return;   /* (any: CheckDynamicAssignable's warning, NoteDynamicElementStore's check) */
    w = stCopy(TC_, array->element);
    w->bits = array->elemBits;
    CheckNumberAssignable(t, value, w, line, "an element", TC_AssignCode, valueExpr);
}

/* Lax mode (TYPING 4.2.1): a value of type any (or of a type parameter) stored into an element of a width (a byte buffer, a word[], an int[8][]) is checked at run time like a store
 * into a variable of the width - the element store itself (ArraySet) cuts, so the compiler converts the value first (ConvertWidth with flag 16) */
static void NoteDynamicWidthStore(FcTC* t, const FcST* e, int elemBits, const FcST* value, FcExpr* valueExpr) {
    int bits = 0, flags = 16 | 4;   /* (4: as a store - a value that is no number is left to the store) */
    /* (a value of a type parameter too: its type argument may be a wider number - `byte Get() { return this.v }` in a `Box<int>`; TYPING 8 phase 4) */
    if (t->cutStore || valueExpr == NULL || e == NULL || !(IsDynamicValue(value) || (value->kind == STK_Dynamic && value->typeParam != NULL))) return;
    if (e->kind == STK_Word) flags |= 8;
    else if (e->kind == STK_Int && e->raw) { bits = 8; flags |= 2; }
    else if ((e->kind == STK_Int || e->kind == STK_Float) && (e->bits || elemBits)) {
        bits = e->bits ? e->bits : elemBits;
        if (e->kind == STK_Float) flags |= 1;
    } else return;
    fcDictPut(t->rr->checkWidths, valueExpr, (void*)(intptr_t)(1 + (bits | flags << 8)));
}
static FcTypeRef* ContextParamType(FcTC* t, const FcST* type);
static void NoteDynamicElementStore(FcTC* t, const FcST* array, const FcST* value, FcExpr* valueExpr) {
    if (array == NULL || array->kind != STK_Array) return;
    NoteDynamicWidthStore(t, array->element, array->closedArray ? array->elemBits : 0, value, valueExpr);
}
static bool IsConstantValue(FcExpr* e);
static void CheckAssignableAt(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr, const char* parameter);

/* ---- A `var` is typed once, at its statement (DECISIONS Nachtrag 22.12.2026: "Wird var x jemals = undefined gesetzt oder auf einen wert, von dem wir
 * nicht sicher wissen, dass er defined ist, wird es automatisch undefined typisiert, nicht defined. Das heisst, dass ab dem var statement klar ist, ob x
 * defined oder undefined werte enthalten kann. Da soll nichts kippen."; docs/spec/DEFINED_LITERALS.md) ----
 * The checker walks the code once, in its order. A `var` given a defined value starts as defined (its pin is not flipped) and stays so until an
 * assignment gives it a value that is not certainly defined: then the pin flips - for good, and for the code before it too: what the checker let pass
 * because the variable counted as defined (a use where `defined` is declared) was held back as a site of the pin and is reported now. A `var` given an
 * array literal is the same for its elements: the literal is a defined array unless a store through the variable (`a[i] = x`, `a = other`) gives a
 * value that is not certainly defined - then it is a plain array from its statement on (FcLitArray.defined, which the compiler reads). What one pinned
 * variable gives another (`var y = x`, `a[0] = x`, `[x, y]`) hangs on the first: its flip flips the other. */
enum { PIN_Report, PIN_Lit };
typedef struct FcPinSite { int kind; bool whenFlipped, error; const char* code; const char* message; int line, source; void* ptr; } FcPinSite;
typedef struct FcVarPin {
    const char* name;
    FcDict* scope;
    bool flipped;      /* it is typed "may be undefined" (an array: a plain array) */
    bool open;         /* a value: it was given one of which nothing is known (no `defined`, no undefined seen - `buffer.length`, a native function): the
                        * variable is as unknown as before, nothing is reported for it, and it is no defined value for others; undefined still flips it */
    bool array;        /* the `var` holds an array */
    FcList* lits;      /* FcLitArray*: the literals given to the variable - defined arrays while the pin is not flipped */
    FcList* sites;     /* FcPinSite* */
    FcList* dependents;   /* FcVarPin* */
} FcVarPin;
static FcVarPin* PinNew(FcTC* t, const char* name, bool array) {
    FcVarPin* pin = (FcVarPin*)fcAlloc(TC_, sizeof *pin);
    memset(pin, 0, sizeof *pin);
    pin->name = name; pin->array = array;
    pin->scope = (FcDict*)t->scopes->items[t->scopes->count - 1];
    pin->lits = fcListNew(TC_); pin->sites = fcListNew(TC_); pin->dependents = fcListNew(TC_);
    fcListAdd(TC_, t->pins, pin);
    return pin;
}
static void PinFlip(FcTC* t, FcVarPin* pin);
static void PinSiteRun(FcTC* t, FcPinSite* site) {
    int previous = t->source;
    if (site->kind == PIN_Lit) {
        FcLitArray* lit = (FcLitArray*)site->ptr;
        lit->defined = false;
        if (lit->owner != NULL) PinFlip(t, (FcVarPin*)lit->owner);
        return;
    }
    t->source = site->source;
    if (site->error) ReportError(t, site->code, site->message, site->line);
    else Report(t, site->code, site->message, site->line);
    t->source = previous;
}
static void PinFlip(FcTC* t, FcVarPin* pin) {
    void* cur;
    int i;
    if (pin == NULL || pin->flipped) return;
    pin->flipped = true;
    for (i = 0; i < pin->lits->count; i++) ((FcLitArray*)pin->lits->items[i])->defined = false;
    if (fcDictTry(pin->scope, pin->name, &cur) && cur != NULL && ((const FcST*)cur)->pin == pin) {
        const FcST* type = (const FcST*)cur;
        if (pin->array && type->kind == STK_Array && type->element != NULL) {
            FcST* plain = stCopy(TC_, type);
            plain->element = stWithNull(TC_, type->element, NUL_Unknown);
            fcDictPut(pin->scope, pin->name, plain);
        } else if (!pin->array) fcDictPut(pin->scope, pin->name, (void*)stWithNull(TC_, type, NUL_MayBeUndefined));
    }
    for (i = 0; i < pin->sites->count; i++) if (((FcPinSite*)pin->sites->items[i])->whenFlipped) PinSiteRun(t, (FcPinSite*)pin->sites->items[i]);
    for (i = 0; i < pin->dependents->count; i++) PinFlip(t, (FcVarPin*)pin->dependents->items[i]);
}
static void PinSite(FcTC* t, FcVarPin* pin, bool whenFlipped, bool error, const char* code, const char* message, int line) {
    FcPinSite* site = (FcPinSite*)fcAlloc(TC_, sizeof *site);
    memset(site, 0, sizeof *site);
    site->kind = PIN_Report; site->whenFlipped = whenFlipped; site->error = error; site->code = code; site->message = message; site->line = line; site->source = t->source;
    fcListAdd(TC_, pin->sites, site);
}
/* the scope of a pin ends (all: the end of the check): what was held back for the case that it never flips is reported */
static void PinFinish(FcTC* t, FcDict* scope, bool all) {
    int i, k, kept = 0;
    if (t->pins == NULL) return;
    for (i = 0; i < t->pins->count; i++) {
        FcVarPin* pin = (FcVarPin*)t->pins->items[i];
        if (!all && pin->scope != scope) { t->pins->items[kept++] = pin; continue; }
        if (!pin->flipped) for (k = 0; k < pin->sites->count; k++) if (!((FcPinSite*)pin->sites->items[k])->whenFlipped) PinSiteRun(t, (FcPinSite*)pin->sites->items[k]);
    }
    t->pins->count = kept;
}
/* a pin that still counts: the value is defined as far as its `var` is */
static FcVarPin* PinLive(const FcST* type) { return type != NULL && type->pin != NULL && !type->pin->flipped ? type->pin : NULL; }
/* Is the value certainly defined, as an element of a literal or a value stored through a pinned `var`? *on: the pin it hangs on (NULL: none) */
static bool CertainlyDefined(const FcST* type, FcExpr* e, FcVarPin** on) {
    *on = NULL;
    if (type == NULL || type->kind == STK_Undefined || type->nul == NUL_MayBeUndefined) return false;
    if (type->nul == NUL_Defined) return true;
    if (type->pin != NULL) { if (type->pin->flipped || type->pin->open) return false; *on = type->pin; return true; }
    if (type->nul == NUL_Inferred) return true;
    if (e == NULL) return false;
    switch (e->kind) {
        case EK_LiteralExpr: return ((FcLiteralExpr*)e)->value.kind != VK_Undefined;
        case EK_InterpolatedStringExpr: case EK_NewExpr: case EK_NewArrayExpr: case EK_NewBufferExpr: case EK_ArrayLiteralExpr: case EK_LambdaExpr: return true;
        case EK_BinaryExpr: return stIsValueKind(type) || type->kind == STK_String;
        case EK_UnaryExpr: return ((FcUnaryExpr*)e)->op == UOP_Trust;
        /* (`Mode.On`, `Ns.Mode.On`: a value of the enum itself) */
        case EK_MemberExpr: {
            FcExpr* target = ((FcMemberExpr*)e)->target;
            const char* name = target->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)target)->name : target->kind == EK_MemberExpr ? ((FcMemberExpr*)target)->name : NULL;
            const char* last;
            if (type->kind != STK_Enum || type->cls == NULL || name == NULL) return false;
            last = strrchr(type->cls, '.');
            return streq0(name, type->cls) || streq0(name, last ? last + 1 : type->cls);
        }
        default: return false;
    }
}
/* the state of an array as far as `defined` goes: 0 a plain array (or not known), 1 a defined one, 2 one of a `var` that counts as defined (its pin) */
static int ArrayDefinedState(const FcST* a) {
    if (a == NULL || a->kind != STK_Array || a->element == NULL || a->element->kind == STK_Array || RelOpen(a->element)) return 0;
    if (a->element->nul == NUL_Defined) return 1;
    return a->element->nul == NUL_Inferred && PinLive(a->element) != NULL && a->element->pin->array ? 2 : 0;
}
static int ParamArrayUse(FcTC* t, FcLambdaParam* p);
#define TC_PlainToDefinedCode "TC057"
#define TC_DefinedCopyCode "TC058"
#define TC_DefinedArgCopyCode "TC059"
/* (a literal for the same type - what a type parameter became for it - is converted like one without a target) */
/* a target with a unit of its own (or `any a[]`, `int:any a[]`: every element keeps its unit) decides, not the finest unit of the elements */
static void LiteralKeepsUnits(FcTC* t, FcExpr* e) {
    FcLitArray* lit;
    FcList* els;
    int i;
    if (e == NULL || e->kind != EK_ArrayLiteralExpr) return;
    if ((lit = (FcLitArray*)fcDictGet(t->rr->literalArrays, e)) != NULL) lit->convert = false;
    els = ((FcArrayLiteralExpr*)e)->elements;
    for (i = 0; i < els->count; i++) LiteralKeepsUnits(t, (FcExpr*)els->items[i]);
}
/* The width of the ints of an array where it is wider than the program's `int` (`int[64] a[]` with `#intwidth 32`); 0: no such array */
static int WideElement(FcTC* t, const FcST* array) {
    const FcST* e = array->element;
    int w;
    if (t->rr->wideExprs == NULL || array->kind != STK_Array || e == NULL || e->kind != STK_Int || e->raw) return 0;
    w = e->bits ? e->bits : array->elemBits ? array->elemBits : array->argBits == ST_PlainBits ? 0 : array->argBits;
    return w > t->programIntWidth ? w : 0;
}
/* A literal that goes into a typed array is made for it (the declaration types it, as before): no array of its own type (FcLitArray.element) */
static void LiteralTakesTarget(FcTC* t, FcExpr* e, const FcST* target) {
    FcLitArray* lit;
    FcList* els;
    int i;
    if (e == NULL || e->kind != EK_ArrayLiteralExpr || target == NULL || target->kind != STK_Array) return;
    if ((lit = (FcLitArray*)fcDictGet(t->rr->literalArrays, e)) != NULL) lit->element = NULL;
    if (WideElement(t, target)) fcDictPut(t->rr->wideExprs, e, (void*)(intptr_t)(1 + WideElement(t, target)));   /* (a literal in it is as wide as its elements) */
    if (target->element == NULL || target->element->kind != STK_Array) return;
    els = ((FcArrayLiteralExpr*)e)->elements;
    for (i = 0; i < els->count; i++) LiteralTakesTarget(t, (FcExpr*)els->items[i], target->element);
}
/* The rules for an array and `defined` (DECISIONS Nachtrag 22.12.2026, point 4: "B muss natuerlich bleiben wie es ist. Wenn die kopie nichts veraendert,
 * kopieren wir implizit, sonst verlangen wir explizit (defined array kopiert implizit in undefined array - umgekehrt nicht)"): a plain array that is held
 * somewhere (a variable, a field, an element) does not go into a defined declaration - TC057, an error; a defined array of a `var` that goes into a
 * plain declaration is copied - TC058, a warning; into a parameter of a method that writes into its array - TC059, a warning (the method changes the copy). */
static void CheckDefinedArray(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, FcExpr* valueExpr, const char* parameter) {
    int state;
    const char* name;
    if (valueExpr == NULL || valueExpr->kind == EK_ArrayLiteralExpr || value->kind != STK_Array || target->kind != STK_Array) return;
    if (value->element == NULL || target->element == NULL || RelOpen(target->element) || target->element->kind == STK_Array || RelOpen(value->element)) return;
    if (value->element->kind != target->element->kind || value->frozen != target->frozen) return;
    state = ArrayDefinedState(value);
    if (target->frozen && state != 0) return;   /* (a frozen array is never copied for its declaration: the elements stay defined) */
    name = valueExpr->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)valueExpr)->name : valueExpr->kind == EK_MemberExpr ? ((FcMemberExpr*)valueExpr)->name : NULL;
    if (target->element->nul == NUL_Defined) {
        const char* message;
        if (state == 1 || !(valueExpr->kind == EK_IdentifierExpr || valueExpr->kind == EK_MemberExpr || valueExpr->kind == EK_IndexExpr)) return;
        message = TF(t, "%s is a plain array ('%s'), but %s is a defined array ('defined %s'): the array would have to change for everyone who holds it - write 'copy%s %s' (a copy that becomes the defined array), or declare the array 'defined' where it is made",
            name ? TF(t, "'%s'", name) : "The value", S_(t, stWithNull(TC_, value, NUL_Unknown)), what, S_(t, target), target->frozen ? TF(t, "!frozen defined %s", S_(t, stThawed(TC_, target))) : "", name ? name : "x");
        if (state == 2) PinSite(t, value->element->pin, true, true, TC_PlainToDefinedCode, message, line);
        else ReportError(t, TC_PlainToDefinedCode, message, line);
        return;
    }
    if (state == 0) return;
    if (parameter != NULL) {
        const char* message;
        if (t->argParam == NULL || ParamArrayUse(t, t->argParam) != 2) return;
        message = TF(t, "%s is a defined array and %s is a plain '%s' that the method writes into: the method gets a copy, the array of the caller does not change - declare the parameter 'defined', or give the method an array declared with its type ('int a[] = ...')",
            name ? TF(t, "'%s'", name) : "The argument", what, S_(t, target));
        if (state == 2) PinSite(t, value->element->pin, false, false, TC_DefinedArgCopyCode, message, line);
        else Report(t, TC_DefinedArgCopyCode, message, line);
        return;
    }
    if (state == 2)
        PinSite(t, value->element->pin, false, false, TC_DefinedCopyCode, TF(t, "'%s' is a defined array (its literal holds no undefined) and %s is a plain '%s': it is copied - give '%s' its type where it is declared ('%s %s[] = [...]') if one array is meant",
            value->element->pin->name, what, S_(t, target), value->element->pin->name, fcSKindLower[value->element->kind == STK_Class || value->element->kind == STK_Enum ? STK_Class : value->element->kind], value->element->pin->name), line);
}
static void CheckAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr) {
    CheckAssignableAt(t, value, target, line, what, code, valueExpr, streq0(code, TC_ArgumentCode) ? what : NULL);
}
/* An array literal is made for its target (TYPING 3.4: the run time types it by the declaration): `IShape shapes[] = [new Sq()]` fits when each
 * element fits the target's element type - nested literals level by level; any other array keeps its element type (invariant). */
static bool LiteralFits(FcTC* t, FcExpr* e, const FcST* v, const FcST* w) {
    FcList* els;
    int i;
    if (e == NULL || e->kind != EK_ArrayLiteralExpr || v->kind != STK_Array || w->kind != STK_Array || v->element == NULL || w->element == NULL) return false;
    els = ((FcArrayLiteralExpr*)e)->elements;
    for (i = 0; i < els->count; i++) {
        FcExpr* x = (FcExpr*)els->items[i];
        if (x->kind == EK_ArrayLiteralExpr && w->element->kind == STK_Array) { if (!LiteralFits(t, x, v->element, w->element) && !TypeFits(t, v->element, w->element)) return false; }
        else if (!TypeFits(t, v->element, w->element)) return false;
    }
    return true;
}
/* An array literal of values into an array of values (`byte b[] = [1, 2, 3]`, `int[8] s[] = [-1, 100]`, `float f[] = [1, 2.5]`): each element as a single value of
 * the target's element type - a number proven to fit, a widening; 1: it takes the type of the target, 0: an element does not fit (reported), -1: no literal of
 * values (an element whose type is not known: the run time checks it) */
static const char* ElementText(FcTC* t, FcExpr* x, const FcST* xt) {
    double lo, hi;
    if (x->kind == EK_IdentifierExpr) return TF(t, "'%s', a '%s'", ((FcIdentifierExpr*)x)->name, S_(t, xt));
    if (xt != NULL && stIsNumber(xt) && (x->kind == EK_LiteralExpr || x->kind == EK_UnaryExpr) && NumberRange(t, x, &lo, &hi, 0) && lo == hi) return TF(t, "%.0f", lo);
    return TF(t, "a '%s'", S_(t, xt));
}
/* an element of a known type that is no string, for a `string[]` literal (it would become its text) */
static bool LiteralElementIsNoText(const FcST* xt, const FcST* we) {
    return we != NULL && we->kind == STK_String && xt != NULL && !RelOpen(xt) && xt->kind != STK_String;
}
static int LiteralValuesFit(FcTC* t, FcExpr* e, const FcST* v, const FcST* w, int line, const char* what, const char* code, FcExpr* top) {
    FcList* els;
    const FcST* we = w->element;
    int i, all = 1;
    if (e == NULL || e->kind != EK_ArrayLiteralExpr || w->kind != STK_Array || we == NULL || RelOpen(we)) return -1;
    if (stIsNumber(we) && !we->raw && we->bits == 0 && stArrayBits(TC_, we, w->elemBits) != ST_PlainBits) { FcST* narrow = stCopy(TC_, we); narrow->bits = w->elemBits; we = narrow; }   /* (`int[8] a[]`) */
    els = ((FcArrayLiteralExpr*)e)->elements;
    for (i = 0; i < els->count; i++) {
        FcExpr* x = (FcExpr*)els->items[i];
        const FcST* xt;
        const char* why;
        if (x->kind == EK_ArrayLiteralExpr && we->kind == STK_Array) {
            int r = LiteralValuesFit(t, x, v && v->element ? v->element : ST_DYNAMIC, we, line, what, code, top);
            if (r == 0) return 0;
            if (r < 0) all = -1;
            continue;
        }
        xt = (const FcST*)fcDictGet(&t->numberTypes, x);
        if (xt == NULL) xt = v && v->kind == STK_Array && v->element ? v->element : ST_DYNAMIC;
        if (xt->kind == STK_Undefined) continue;   /* (`[undefined, 7]`: undefined is 0 in a buffer) */
        if (RelOpen(xt)) { all = -1; continue; }
        /* (a literal is as strict as an array of the type its values give - DECISIONS Nachtrag 22.12.2026 (5): a `string[]` takes only strings; the
         * conversion to text of a single value, D14, does not reach into a literal - the typed copy converts) */
        if (LiteralElementIsNoText(xt, we)) {
            ReportError(t, code, TF(t, "Cannot assign the array literal to %s of type '%s': its element %d (%s) is no string - a literal takes only values of its element type; "
                "'copy!%s [...]' converts the elements to their text", what, S_(t, w), i, ElementText(t, x, xt), S_(t, w)), line);
            return 0;
        }
        why = NumberWhy(t, xt, we, x);
        /* (a value of another kind - `[1, "z"]`, `['a']` for an array of int: known not to fit, the ArgumentException of the run time - an error here, like
         * the string case; DECISIONS Nachtrag 22.12.2026 (5) "die strenge Variante". A raw buffer keeps its own conversion.) */
        if (why == NULL && !we->raw && we->kind != STK_Word && (!TypeFitsAt(t, xt, we, REL_VALUE, 0, NULL) || (xt->kind == STK_Char && stIsNumber(we)))) {
            ReportError(t, code, TF(t, "Cannot assign the array literal to %s of type '%s': its element %d (%s) is no %s - a literal takes only values of its element type%s",
                what, S_(t, w), i, ElementText(t, x, xt), we->kind == STK_Float ? "number" : fcSKindLower[we->kind],
                xt->kind == STK_Char && stIsNumber(we) ? TF(t, "; the code of a char is the cast 'x!%s'", fcSKindLower[we->kind]) : ""), line);
            return 0;
        }
        if (why == NULL && !TypeFitsAt(t, xt, we, REL_VALUE, 0, NULL)) { all = -1; continue; }
        if (why != NULL) {
            ReportError(t, code, TF(t, "Cannot assign the array literal to %s of type '%s': its element %d (%s) - %s", what, S_(t, w), i,
                ElementText(t, x, xt), why), line);
            return 0;
        }
    }
    (void)top;
    return all;
}
/* A literal for an array of a class: an element that is a number, a bool, a char or a string is no object of the class - known here, an error like the
 * ArgumentException of the run time (false: reported). An interface or `class` takes what the run time lets in. */
static bool LiteralObjectsFit(FcTC* t, FcExpr* e, const FcST* w, int line, const char* what, const char* code) {
    FcList* els;
    int i;
    if (e == NULL || e->kind != EK_ArrayLiteralExpr || w->kind != STK_Array || w->element == NULL) return true;
    els = ((FcArrayLiteralExpr*)e)->elements;
    for (i = 0; i < els->count; i++) {
        FcExpr* x = (FcExpr*)els->items[i];
        const FcST* xt;
        if (w->element->kind == STK_Array) { if (!LiteralObjectsFit(t, x, w->element, line, what, code)) return false; continue; }
        if (w->element->kind != STK_Class || w->element->cls == NULL) return true;
        xt = (const FcST*)fcDictGet(&t->numberTypes, x);
        if (xt == NULL || xt->kind == STK_Undefined || RelOpen(xt) || !(stIsValueKind(xt) || xt->kind == STK_String)) continue;
        if (TypeFitsAt(t, xt, w->element, REL_VALUE, 0, NULL)) continue;
        ReportError(t, code, TF(t, "Cannot assign the array literal to %s of type '%s': its element %d (%s) is no %s - a literal takes only values of its element type",
            what, S_(t, w), i, ElementText(t, x, xt), S_(t, w->element)), line);
        return false;
    }
    return true;
}
/* `int lambda<int> fs[] = [(int x) => 1, (int x) => 2m]`: lambdas of different types have no type in common, the literal is made for its target - what an
 * element gives in a known unit that the lambda type does not take is the error of the same lambda alone (a literal whose lambdas are all of one type is
 * compared as an array: TC001). */
static void LiteralLambdaUnits(FcTC* t, FcExpr* e, const FcST* w, int line, const char* what) {
    FcList* els = ((FcArrayLiteralExpr*)e)->elements;
    int i;
    for (i = 0; i < els->count; i++) {
        FcExpr* x = (FcExpr*)els->items[i];
        const FcST* xt;
        if (x->kind == EK_ArrayLiteralExpr && w->element->kind == STK_Array) { LiteralLambdaUnits(t, x, w->element, line, what); continue; }
        if (x->kind != EK_LambdaExpr || w->element->kind != STK_Lambda || w->element->ret == NULL) continue;
        xt = (const FcST*)fcDictGet(&t->lambdaNumbers, x);
        if (xt == NULL) continue;
        t->lambdaResult = w->element->ret; t->returnPlain = w->element->plainResult;
        CheckUnitAssignable(t, xt, w->element->ret, x->line > 0 ? x->line : line, TF(t, "the result of element %d of %s", i + 1, what), NULL);
        t->lambdaResult = NULL;
    }
}
/* `float:m lambda<int> fs[] = [(int x) => 1.5cm]`: the lambdas of the literal differ from its target only in the unit they give - each is one that is
 * written where its type stands (LiteralLambdaUnits, the call converts) */
static bool LiteralLambdaConverts(FcTC* t, const FcST* own, const FcST* target) {
    const FcST* leaf = target;
    FcST* same;
    while (leaf->kind == STK_Array && leaf->element) leaf = leaf->element;
    if (own->kind != STK_Lambda || leaf->kind != STK_Lambda || own->ret == NULL || leaf->ret == NULL || !stIsNumber(own->ret) || !stIsNumber(leaf->ret)
        || own->ret->kind != leaf->ret->kind || own->ret->raw != leaf->ret->raw || own->plainResult || !(leaf->ret->anyUnit || (leaf->ret->unit && !fcUIsUnitless(leaf->ret->unit)))) return false;
    same = stCopy(TC_, own);
    same->ret = leaf->ret;
    return SameTypeArg(t, same, leaf, 0, NULL);
}
/* parameter: the value is an argument, and this names the parameter (TC037 in place of TC034); NULL: it is not */
/* A number for a type parameter whose conditions name only numbers (`where T is of int, is of float`): every `T` takes it (`T sum = 0`). */
static FcTypeParam* WhereParamOf(FcTC* t, const FcST* arg);
static bool NumberForNumberParam(FcTC* t, const FcST* value, const FcST* target) {
    const FcTypeParam* own = stIsNumber(value) ? WhereParamOf(t, target) : NULL;
    int g, k;
    if (t->averageRef != NULL && stIsNumber(value)) return true;   /* (an average is the float it was computed as: GuardValue) */
    if (own == NULL || own->constraintGroups->count == 0) return false;
    for (g = 0; g < own->constraintGroups->count; g++) {
        FcList* l = ((FcTypeConstraintGroup*)own->constraintGroups->items[g])->constraints;
        bool number = false;
        for (k = 0; k < l->count && !number; k++) {
            const FcTypeConstraint* tc = (const FcTypeConstraint*)l->items[k];
            number = tc->kind == TCK_IsOf && tc->type != NULL && tc->type->arrayRank == 0
                && (streq0(tc->type->baseName, "int") || streq0(tc->type->baseName, "float") || streq0(tc->type->baseName, "word") || streq0(tc->type->baseName, "byte"));
        }
        if (!number) return false;
    }
    return true;
}
/* the `c ? a : b` in a value whose condition may be undefined (also one in a branch of another), NULL: none */
static const FcConditionalExpr* UndefinedCond(FcTC* t, FcExpr* e) {
    const FcConditionalExpr* in;
    if (e == NULL || e->kind != EK_ConditionalExpr) return NULL;
    if (fcDictHas(&t->undefinedConds, e)) return (const FcConditionalExpr*)e;
    in = UndefinedCond(t, ((FcConditionalExpr*)e)->then);
    return in != NULL ? in : UndefinedCond(t, ((FcConditionalExpr*)e)->otherwise);
}
static const char* CondText(FcTC* t, const FcExpr* e) {   /* (`up`, `this.up`, `a.IsUp()`: what fits a message) */
    const FcExpr* c;
    if (e->kind == EK_ThisExpr) return "this";
    if (e->kind == EK_IdentifierExpr) return ((const FcIdentifierExpr*)e)->name;
    if (e->kind == EK_MemberExpr) return TF(t, "%s.%s", CondText(t, ((const FcMemberExpr*)e)->target), ((const FcMemberExpr*)e)->name);
    if (e->kind == EK_CallExpr) { c = ((const FcCallExpr*)e)->callee; return TF(t, "%s(%s)", CondText(t, c), ((const FcCallExpr*)e)->args->count ? "..." : ""); }
    return "x";
}
static void fcPutGuard(FcTC* t, FcExpr* valueExpr, FcTypeRef* type, const char* what);
static FcTypeRef* fcTcTypeRef(FcTC* t, const char* name, int bitWidth);
static const FcST* LeafOf(const FcST* s) { while (s->kind == STK_Array && s->element != NULL) s = s->element; return s; }
/* a value whose type is not known goes into a `T a[]` (a `T[]` result): an array of the type `T` stands for, checked as `x!T[]` checks it */
static void GuardParamArray(FcTC* t, FcExpr* valueExpr, const FcST* target) {
    const FcST* leaf = target;
    FcTypeRef* type;
    int rank = 0;
    while (leaf->kind == STK_Array && leaf->element != NULL) { leaf = leaf->element; rank++; }
    if (leaf->paramName == NULL || WhereParamOf(t, leaf) == NULL) return;
    type = fcTcTypeRef(t, leaf->paramName, FC_NULL_INT);
    type->arrayRank = rank;
    fcPutGuard(t, valueExpr, type, "");
}
/* A `throw` as a branch of an expression: what it has when it was resumed is the value of the whole */
static bool ThrowsAsBranch(const FcExpr* e) {
    if (e == NULL) return false;
    if (e->kind == EK_ThrowExpr) return true;
    if (e->kind == EK_ConditionalExpr) return ThrowsAsBranch(((const FcConditionalExpr*)e)->then) || ThrowsAsBranch(((const FcConditionalExpr*)e)->otherwise);
    if (e->kind == EK_BinaryExpr) {
        FcBinaryOp op = ((const FcBinaryExpr*)e)->op;
        return (op == BOP_And || op == BOP_Or || op == BOP_Coalesce) && (ThrowsAsBranch(((const FcBinaryExpr*)e)->left) || ThrowsAsBranch(((const FcBinaryExpr*)e)->right));
    }
    return false;
}
static void NoteResumeIn(FcTC* t, FcDict* places, const void* at, FcExpr* expr, const FcST* type);
static void CheckAssignableAt(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, const char* code, FcExpr* valueExpr, const char* parameter) {
    if (t->rr->resumeThrows && ThrowsAsBranch(valueExpr)) NoteResumeIn(t, t->rr->resumeThrows, valueExpr, valueExpr, target);
    if (target->nul == NUL_Defined && value->nul == NUL_MayBeUndefined) {
        const FcConditionalExpr* open = UndefinedCond(t, valueExpr);
        if (open != NULL)   /* (DECISIONS "Lücken der Typisierung", 2: not translated, in lax mode neither) */
            ReportError(t, TC_UndefinedCode, TF(t, "The condition of '?:' may be undefined, then the result is undefined too - but %s is 'defined %s': say what an undefined condition means, '(%s ?? false) ? ... : ...'",
                what, S_(t, target), CondText(t, open->condition)), line);
        else if (value->kind == STK_Undefined && valueExpr != NULL && valueExpr == t->firstValueOf)   /* (it never fits: DECISIONS "Lücken der Typisierung", 8) */
            ReportError(t, code, TF(t, "undefined never fits %s: it is 'defined %s' - give it a value, or leave 'defined' out", what, S_(t, target)), line);
        else if (value->kind == STK_Undefined)
            Report(t, TC_UndefinedCode, TF(t, "undefined goes into %s, which is 'defined %s': that is an ArgumentException at run time", what, S_(t, target)), line);
        else {
            const char* name = valueExpr && valueExpr->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)valueExpr)->name : NULL;
            Report(t, TC_UndefinedCode, TF(t, "%s may be undefined, but %s is 'defined %s': it is checked at run time - give it a value that is defined, or write 'trust %s' if it certainly is",
                name ? TF(t, "'%s'", name) : "The value", what, S_(t, target), name ? name : "x"), line);
        }
    }
    /* (a `var` that counts as defined so far: reported when an assignment further down types it "may be undefined" - PinFlip) */
    /* (an element of a `var` array too: when its pin flips it is a plain array) */
    if (target->nul == NUL_Defined && value->nul != NUL_Defined && value->nul != NUL_MayBeUndefined && PinLive(value) != NULL && value->kind != STK_Undefined) {
        const char* name = valueExpr && valueExpr->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)valueExpr)->name : NULL;
        PinSite(t, value->pin, true, false, TC_UndefinedCode, TF(t, "%s may be undefined, but %s is 'defined %s': it is checked at run time - give it a value that is defined, or write 'trust %s' if it certainly is",
            name ? TF(t, "'%s'", name) : "The value", what, S_(t, target), name ? name : "x"), line);
    }
    if (value->kind == STK_Undefined && target->nul == NUL_Defined) return;
    if (valueExpr != NULL && target->kind == STK_Array && t->source > 0 && !t->intoField   /* (a field checks what it takes itself) */
        && (stIsDynamic(value) || valueExpr->kind == EK_ArrayLiteralExpr) && stIsDynamic(LeafOf(value)) && LeafOf(value)->typeParam == NULL && (streq0(code, TC_AssignCode) || streq0(code, TC_ReturnCode)))
        GuardParamArray(t, valueExpr, target);
    if (stIsDynamic(target) && target->typeParam != NULL && !t->bodySpecialized && !NumberForNumberParam(t, value, target)
        && (!RelOpen(value) || (value->typeParam != NULL && !streq0(value->typeParam, target->typeParam) && WhereParamOf(t, value) != NULL))) {
        const FcTypeParam* own = WhereParamOf(t, target);
        const FcTypeParam* other = value->typeParam != NULL ? WhereParamOf(t, value) : NULL;
        if (own != NULL) {
            ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s': '%s' is a type parameter, it stands for any type - only a value of type '%s' fits (one of type 'any' is checked at run time)",
                other != NULL ? other->name : S_(t, value), what, own->name, own->name, own->name), line);
            return;
        }
    }
    if (valueExpr != NULL && valueExpr->kind == EK_ArrayLiteralExpr && target->kind == STK_Array) {
        const FcST* leaf = target;
        bool wide = false;
        while (leaf != NULL && leaf->kind == STK_Array) { wide = WideElement(t, leaf) != 0; leaf = leaf->element; }
        LiteralTakesTarget(t, valueExpr, target);
        if (leaf == NULL || leaf->typeParam == NULL) {   /* (`T a[]`: the elements say what T is) */
            const FcLitArray* lit = (const FcLitArray*)fcDictGet(t->rr->literalArrays, valueExpr);
            if (wide || leaf == NULL || lit == NULL || lit->unit == NULL || !stIsNumber(leaf) || (leaf->kind == STK_Float) != lit->floats || leaf->unit == NULL || leaf->unitIsDimension || !fcUEquals(leaf->unit, lit->unit)) LiteralKeepsUnits(t, valueExpr);
        }
    }
    CheckDefinedArray(t, value, target, line, what, valueExpr, parameter);
    if (value->kind == STK_Class && streq0(value->cls, "LambdaExpression") && target->kind == STK_Lambda && valueExpr != NULL) { fcSetAdd(t->rr->treeToCompiled, valueExpr); return; }
    if (valueExpr != NULL && valueExpr->kind == EK_LambdaExpr && value->kind == STK_Lambda && target->kind == STK_Lambda && value->params != NULL) {
        /* (a lambda literal's declared parameters are checked against its target where it is typed - InferLambda: once) */
        FcST* plain = stCopy(TC_, value);
        plain->params = NULL;
        value = plain;
    }
    {   /* (a literal takes the type of its target: one of objects when each element fits, one of values when each element fits as a single value - a literal
         * proven in range, TYPING 4.2, phase 3) */
        const FcST* inner = target;
        while (inner->kind == STK_Array && inner->element) inner = inner->element;
        if (inner->kind == STK_Class && valueExpr != NULL && valueExpr->kind == EK_ArrayLiteralExpr && target->kind == STK_Array
            && !LiteralObjectsFit(t, valueExpr, target, line, what, code)) return;
        if ((inner->kind == STK_Class || inner->kind == STK_Object) && LiteralFits(t, valueExpr, value, target)) value = target;
        /* (a literal for an array of `any`: it is made without an element type - what an `any[]` is) */
        else if (valueExpr != NULL && valueExpr->kind == EK_ArrayLiteralExpr && value->kind == STK_Array && target->kind == STK_Array && RelDeclaredAny(inner)) value = target;
        else if (valueExpr != NULL && valueExpr->kind == EK_ArrayLiteralExpr && value->kind == STK_Array && target->kind == STK_Array && (IsValueOrText(inner) || inner->kind == STK_Word)) {
            int fits = LiteralValuesFit(t, valueExpr, value, target, line, what, code, valueExpr);
            if (fits == 0) return;
            if (fits > 0) { CheckUnitAssignable(t, value, target, line, what, valueExpr); value = target; }   /* (the units of its elements: TC006, TC017) */
        }
        /* (a literal whose elements have no common type - `[1, "z"]`, `[f, g]` of lambdas, a value of type `any` in it - is no `any[]` that goes
         * into a typed array: it is made for its target, and the run time checks each element where it is typed, as before) */
        if (value != target && valueExpr != NULL && valueExpr->kind == EK_ArrayLiteralExpr && value->kind == STK_Array && target->kind == STK_Array) {
            const FcST* own = value;
            int rank = 0, wanted = 0;
            while (own->kind == STK_Array && own->element) { own = own->element; rank++; }
            { const FcST* w = target; while (w->kind == STK_Array && w->element) { w = w->element; wanted++; } }
            if ((RelDeclaredAny(own) || (rank == wanted && LiteralLambdaConverts(t, own, target))) && rank <= wanted) {
                bool plain = t->returnPlain;
                LiteralLambdaUnits(t, valueExpr, target, line, what);
                t->returnPlain = plain;
                value = target;
            }
        }
    }
    if (CheckClassAssignable(t, value, target, line, what, code, valueExpr)) return;
    if (CheckArrayKeepsType(t, value, target, line, what)) return;
    CheckDynamicAssignable(t, value, target, line, what, code, valueExpr);
    if (CheckNumberAssignable(t, value, target, line, what, code, valueExpr)) return;
    /* a value whose type is KNOWN to be no fit for the target: an error in both modes (decision of 13.12.2026; the cases above are the same). What is only not known - the
     * value is `any` - is CheckDynamicAssignable's: a warning in lax mode, an error in strict mode */
    if (!TypeFits(t, value, target)) {
        if ((value->kind == STK_Int || value->kind == STK_Word) && target->kind == STK_Char && valueExpr != NULL) {   /* (TYPING 4.5: a code becomes a char only by a cast) */
            const char* name = valueExpr->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)valueExpr)->name : "x";
            ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type 'char': a number becomes a char only by a cast - write '%s!char' (the char of that code, it throws for a value that is no code point)",
                NumberText(t, value), what, name), line);
            return;
        }
        ReportError(t, code, TF(t, "Cannot assign a value of type '%s' to %s of type '%s'", S_(t, value), what, S_(t, target)), line);
        return;
    }
    if (value->kind == STK_Char && target->kind == STK_Int && valueExpr != NULL) fcDictPut(t->rr->widenChars, valueExpr, (void*)1);   /* (the code of the char: CompileExpr) */
    if (parameter && CheckNumberAsText(t, value, target, parameter, line)) { /* TC037 says it */ }
    else if (Strict(t) && target->kind == STK_String && !stIsDynamic(value) && value->kind != STK_String && value->kind != STK_Undefined)
        Report(t, TC_TextConversionCode, TF(t, "A value of type '%s' goes into %s, which is a 'string': it becomes its text (ToString()) - write '.ToString()' or '\"\" + ...' where that is meant", S_(t, value), what), line);
    if (CutsWide(t, value, target) && t->cutStore) {
        FcBinaryExpr* sum = valueExpr != NULL && valueExpr->kind == EK_BinaryExpr ? (FcBinaryExpr*)valueExpr : NULL;
        double lo, hi, tlo, thi;
        int bits = target->wide ? target->wide : t->programIntWidth;   /* (an int[32] of a program with 16 bits is wider than its int) */
        bool ranged = NumberTypeRange(t, target, &tlo, &thi);
        const char* literal = sum != NULL && !(ranged && NumberRange(t, valueExpr, &lo, &hi, 0) && lo >= tlo && hi <= thi) ? WideLiteralText(t, sum->right) : NULL;
        if (literal != NULL && target->wide && ranged && NumberRange(t, sum->right, &lo, &hi, 0) && lo >= tlo && hi <= thi) literal = NULL;   /* (`m += 70000` of an int[32]) */
        if (literal != NULL)   /* (`n += 3000000000`: the literal goes into the plain int, as in `n = 3000000000`; a result proven to fit does not come here: `n %= 3000000000`) */
            ReportError(t, code, TF(t, target->wide ? "%s does not fit the 'int[%d]' that %s is - declare 'int[64]', or write '%s$int[32]' (cuts it)" : "%s does not fit the plain 'int' of %d bits that %s is in this program - declare 'int[64]', or write '%s$int' (cuts it)", literal, bits, what, literal), line);
        else if (sum != NULL && sum->checked) fcDictPut(t->rr->checkWidths, valueExpr, (void*)(intptr_t)(1 + (bits | (16 | 4) << 8)));   /* (`n += wide`: the sum must fit) */
        else {   /* (a wider int into a plain int otherwise wants a cast: NumberWhy) */
            Report(t, TC_WideIntCode, TF(t, "An int[%d] goes into %s, a%s int of %d bits in this program: it is cut - declare int[%d], or cut it on purpose ($int)", value->wide, what, target->wide ? "n" : " plain", bits, value->wide), line);
            if (valueExpr != NULL) fcDictPut(t->rr->checkWidths, valueExpr, (void*)(intptr_t)(1 + (bits | 4 << 8)));
        }
    }
    CheckUnitAssignable(t, value, target, line, what, valueExpr);
}

/* what a whole number loses in a coarser unit: 0 nothing (`200cm` in m), 1 it is a constant and loses (`50cm` in m), 2 it may (its value is not known here) */
static int UnitLoss(FcTC* t, const FcST* v, const FcU* to, FcExpr* e) {
    const FcU* from = v->unit;
    double lo, hi, factor;
    bool constant;
    if (v->kind != STK_Int || from == NULL || to == NULL || v->unitIsDimension || fcUEquals(from, to) || !fcUCompatible(from, to) || !fcUIsLinear(from) || !fcUIsLinear(to)) return 0;
    factor = fcUConversionFactorTo(from, to);
    constant = e != NULL && (e->kind == EK_LiteralExpr || e->kind == EK_UnaryExpr) && NumberRange(t, e, &lo, &hi, 0) && lo == hi;
    if (constant) { double x = lo * factor; return fabs(x - round(x)) > 1e-9 * fmax(1.0, fabs(x)) ? 1 : 0; }
    return factor < 1 ? 2 : 0;
}
static void ReportUnitLoss(FcTC* t, const FcU* from, const FcU* to, int element, int line) {
    Report(t, TC_UnitLossCode, TF(t, "A whole number in '%s' converted into '%s' may lose its fraction (%sdeclare a float or a finer unit)", UnitText(t, from), UnitText(t, to),
        element > 0 ? TF(t, "element %d of the literal; ", element) : ""), line);
}
/* the elements of a literal for an array of whole numbers with a unit: `int:m a[] = [1m, 50cm]` (one report) */
static bool LiteralUnitLoss(FcTC* t, FcExpr* e, const FcU* to, int line) {
    FcList* els = ((FcArrayLiteralExpr*)e)->elements;
    int i;
    for (i = 0; i < els->count; i++) {
        FcExpr* x = (FcExpr*)els->items[i];
        const FcST* xt;
        if (x->kind == EK_ArrayLiteralExpr) { if (LiteralUnitLoss(t, x, to, line)) return true; continue; }
        xt = (const FcST*)fcDictGet(&t->numberTypes, x);
        if (xt != NULL && stIsNumber(xt) && UnitLoss(t, xt, to, x)) { ReportUnitLoss(t, xt->unit, to, i + 1, line); return true; }
    }
    return false;
}
static void CheckUnitAssignable(FcTC* t, const FcST* value, const FcST* target, int line, const char* what, FcExpr* valueExpr) {
    const FcU* from;
    const FcU* to;
    if (valueExpr != NULL && valueExpr->kind == EK_ArrayLiteralExpr && target->kind == STK_Array) {
        const FcST* leaf = target;
        while (leaf->kind == STK_Array && leaf->element) leaf = leaf->element;
        if (leaf->kind == STK_Int && !leaf->raw && leaf->unit && !leaf->unitIsDimension) {
            const FcST* own = value;
            LiteralUnitLoss(t, valueExpr, leaf->unit, line);
            while (own->kind == STK_Array && own->element) own = own->element;
            if (stIsNumber(own) && own->unit && fcUCompatible(own->unit, leaf->unit)) return;   /* (each element is checked, not the type they share) */
        }
    }
    if (value->kind == STK_Array && target->kind == STK_Array && value->element && target->element) {
        CheckUnitAssignable(t, value->element, target->element, line, streq0(what, "an element") ? what : TF(t, "an element of %s", what), NULL);
        return;
    }
    if (target->raw) {
        if (stIsNumber(value) && value->unit && !fcUIsUnitless(value->unit))
            ReportError(t, TC_RawUnitCode, TF(t, "A value in '%s' cannot be stored in %s of type '%s': 'byte' and 'word' are raw data without a unit (take the number with '::unitless')", UnitText(t, value->unit), what, S_(t, target)), line);
        return;
    }
    if (valueExpr != NULL && target->kind == STK_Float && (stIsDynamic(value) || value->kind == STK_Int || value->kind == STK_Word))
        fcDictPut(t->rr->unitChecks, valueExpr, (void*)"#any");
    if (valueExpr != NULL && stIsNumber(target) && target->unit && fcUIsUnitless(target->unit) && !target->unitIsDimension
        && (stIsDynamic(value) || (stIsNumber(value) && !(value->unit && fcUIsUnitless(value->unit)))))
        fcDictPut(t->rr->unitChecks, valueExpr, (void*)(target->kind == STK_Float ? "#unitless" : "unitless"));
    if (valueExpr != NULL && stIsNumber(target) && target->unit && !fcUIsUnitless(target->unit) && !target->unitIsDimension
        && (stIsDynamic(value) || (stIsNumber(value) && !fcUEquals(target->unit, value->unit)))) {
        const char* demand = DemandTextOf(t, target->unit);
        if (demand) fcDictPut(t->rr->unitChecks, valueExpr, (void*)(target->kind == STK_Float ? TF(t, "#%s", demand) : demand));
        /* (a narrower `int` of the program: what the number is in the unit of the declaration must fit it) */
        if (demand && t->programIntWidth > 0 && t->programIntWidth < 64 && target->kind == STK_Int && !target->raw && !target->bits && !target->wide && !fcDictHas(t->rr->checkWidths, valueExpr))
            fcDictPut(t->rr->checkWidths, valueExpr, (void*)(intptr_t)(1 + (t->programIntWidth | (t->cutStore ? 4 : 4 | 16) << 8)));
    }
    if (!stIsNumber(value) || !stIsNumber(target) || !value->unit) return;
    /* (`int lambda<int> k = x => 3m`: the lambda type promises a number without a unit - what it gives where its unit is not known here, the call checks) */
    from = value->unit; to = target->unit ? target->unit : target == t->lambdaResult && t->returnPlain ? FC_UNITLESS : NULL;
    if (to == NULL) return;
    if ((fcUIsUnitless(from) && to->u.unitlessConverter != NULL) || (fcUIsUnitless(to) && from->u.unitlessConverter != NULL)) return;
    if (!fcUCompatible(from, to)) {
        const char* text = TF(t, "A value in '%s' does not fit %s in '%s%s'", UnitText(t, from), what, target->unitIsDimension ? "any " : "", UnitText(t, to));
        /* (the result of a lambda literal: an error in both modes, DECISIONS Nachtrag 25.12.2026 (4); so a constant as an initializer or a default value: it never fits, "Lücken der Typisierung" 8) */
        if (target == t->lambdaResult || (valueExpr != NULL && valueExpr == t->firstValueOf && IsConstantValue(valueExpr))) ReportError(t, TC_UnitCode, text, line); else Report(t, TC_UnitCode, text, line);
        return;
    }
    if (!target->unitIsDimension && target->kind == STK_Int && UnitLoss(t, value, to, valueExpr)) ReportUnitLoss(t, from, to, 0, line);
}

/* DemandText(Unit): the text when Unit.Parse reads the same unit back from it */
static const char* DemandTextOf(FcTC* t, const FcU* unit) {
    const char* text = fcUText(TC_, unit);
    volatile bool same = false;
    FC_TRY(TC_) {
        same = fcUEquals(fcUParse(TC_, text), unit);
    } FC_CATCH(TC_) {
        same = false;
    } FC_END_TRY;
    return same ? text : NULL;
}

static bool DerivesFrom(FcTC* t, const char* derived, const char* baseName) {
    int guard, k;
    if (IsInterface(t, derived)) return fcListHasStr(InterfaceClosure(t, derived), baseName);
    for (guard = 0; guard < 64; guard++) {
        FcClassDecl* decl;
        const char* next = NULL;
        bool allKnown = true;
        if (streq0(derived, baseName)) return true;
        decl = (FcClassDecl*)fcDictGet(t->classes, derived);
        if (decl && decl->baseRefs)
            for (k = 0; k < decl->baseRefs->count; k++) {
                const char* n = NameOf(t, (FcTypeRef*)decl->baseRefs->items[k]);
                if (IsInterface(t, n) && fcListHasStr(InterfaceClosure(t, n), baseName)) return true;
            }
        if (!decl || !decl->baseRefs || decl->baseRefs->count == 0) return false;
        /* (the bases by the names they resolve to where the class is declared - `Shape` in namespace UI is UI.Shape, also next to a global Shape) */
        for (k = 0; k < decl->baseRefs->count; k++) {
            const char* n = NameOf(t, (FcTypeRef*)decl->baseRefs->items[k]);
            if (streq0(n, baseName) || streq0(PlainName(t, n), baseName)) return true;
        }
        for (k = 0; k < decl->baseRefs->count && !next; k++) {
            const char* n = NameOf(t, (FcTypeRef*)decl->baseRefs->items[k]);
            if (fcDictHas(t->classes, n)) next = n;
        }
        if (next == NULL) {
            /* (a base the checker does not know may derive from anything; interfaces are known) */
            for (k = 0; k < decl->baseRefs->count; k++) {
                const char* n = NameOf(t, (FcTypeRef*)decl->baseRefs->items[k]);
                if (!fcDictHas(t->classes, n) && !IsInterface(t, n)) allKnown = false;
            }
            return !allKnown;
        }
        derived = next;
    }
    return true;
}

static bool IsInterface(FcTC* t, const char* name) { return name && fcDictHas(&t->interfaces, name) && !fcDictHas(t->classes, name); }

static FcList* InterfaceClosure(FcTC* t, const char* name) {
    FcList* known = (FcList*)fcDictGet(&t->interfaceClosures, name);
    FcList* result;
    FcList* pending;
    if (known) return known;
    result = fcListNew(TC_);
    pending = fcListNew(TC_);
    fcListAdd(TC_, pending, (void*)name);
    while (pending->count > 0) {
        const char* n = (const char*)pending->items[--pending->count];
        FcInterfaceDecl* id;
        int i;
        if (fcListHasStr(result, n)) continue;
        fcListAdd(TC_, result, (void*)n);
        if (!(id = (FcInterfaceDecl*)fcDictGet(&t->interfaces, n))) continue;
        if (id->baseRefs) for (i = id->baseRefs->count - 1; i >= 0; i--) fcListAdd(TC_, pending, (void*)NameOf(t, (FcTypeRef*)id->baseRefs->items[i]));
    }
    fcDictPut(&t->interfaceClosures, name, result);
    return result;
}

static FcDict* MapFor(FcTC* t, FcList* typeParams, FcList* args) {
    FcDict* map;
    int i;
    if (!typeParams || typeParams->count == 0) return NULL;
    map = fcDictNew(TC_, FC_KEY_STR);
    for (i = 0; i < typeParams->count; i++)
        fcDictPut(map, ((FcTypeParam*)typeParams->items[i])->name, args && i < args->count ? args->items[i] : (void*)ST_DYNAMIC);
    return map;
}
/* `defined int[]`: the array type whose elements are never undefined, a type argument of its own - of one whose elements are a type that says what they are and
 * can be undefined at all (`defined byte[]` is `byte[]`; a `defined T` with an `int[][]` for `T` the `int[][]`) */
static const FcST* DefinedArrayArg(FcTC* t, const FcST* d) {
    const FcST* e = d->element;
    FcST* r;
    if (e == NULL || e->raw || e->kind == STK_Word || e->kind == STK_Array || e->kind == STK_Lambda || e->kind == STK_Object || e->kind == STK_Undefined || (e->kind == STK_Dynamic && e->typeParam == NULL)) return d;
    r = stCopy(TC_, d);
    r->da = true;
    if (stIsValueKind(e)) r->element = stWithNull(TC_, e, NUL_Defined);
    return r;
}
/* `T[]` in a type argument, `T` = `int`: an `int[]` as a written one, whose elements have the plain width (a `List<int[8][]>` is no `List<T[]>` of a `Box<int>`) */
static const FcST* PlainArrayArg(FcTC* t, const FcST* d) {
    const FcST* e = d->element;
    FcST* r;
    if (e == NULL || d->argBits) return d;
    if (e->kind == STK_Array) {
        const FcST* inner = PlainArrayArg(t, e);
        if (inner == e) return d;
        r = stCopy(TC_, d);
        r->element = inner;
        return r;
    }
    if (!stIsNumber(e) || e->raw || e->bits) return d;
    r = stCopy(TC_, d);
    r->argBits = ST_PlainBits;
    if (e->unit && !e->anyUnit && fcUIsUnitless(e->unit)) r->element = stWithUnit(TC_, e, NULL, false);   /* (an array written `int[]` says no unit) */
    return r;
}
/* a type argument as written: `defined int` is one of its own (`da`); of a plain one nothing says that a value of it is defined */
static const FcST* TypeArgOf(FcTC* t, const FcTypeRef* ref, FcDict* map) {
    const FcST* d = Declared(t, ref, 0, map);
    if (d == NULL) return ST_DYNAMIC;
    d = stOpenArray(TC_, d);
    if (d->kind == STK_Array) {
        if (ref->arrayRank > 0 && map != NULL && fcDictHas(map, ref->baseName)) d = PlainArrayArg(t, d);
        if (ref->nonNull && !d->da) return DefinedArrayArg(t, d);
        if (!d->da && d->element && d->element->nul == NUL_Defined) {   /* (`List<T>` with the `T` of a defined array given to `T a`: a list of `int[]`) */
            FcST* r = stCopy(TC_, d);
            r->da = true;
            return stNoDa(TC_, r);
        }
        return d;
    }
    if (ref->nonNull && !d->da) { FcST* r = stCopy(TC_, d); r->da = true; r->nul = NUL_Defined; return r; }
    return d->da || d->nul == NUL_Unknown ? d : stWithNull(TC_, d, NUL_Unknown);
}
static FcList* fcMapArgs(FcTC* t, FcList* typeArgs, FcDict* map) {
    FcList* l;
    int i;
    if (!typeArgs) return NULL;
    l = fcListNew(TC_);
    for (i = 0; i < typeArgs->count; i++) { fcListAdd(TC_, l, (void*)TypeArgOf(t, (FcTypeRef*)typeArgs->items[i], map)); }
    return l;
}

static FcChainEntry* fcEntry(FcTC* t, void* decl, FcDict* map, FcList* args) { FcChainEntry* e = (FcChainEntry*)fcAlloc(TC_, sizeof *e); e->decl = decl; e->map = map; e->args = args; return e; }

/* InterfaceChain */
static FcList* InterfaceChain(FcTC* t, const FcST* receiver) {
    FcList* out = fcListNew(TC_);
    FcDict* seen;
    FcList* qNames;
    FcList* qArgs;
    int head = 0, k;
    if (receiver->cls == NULL || !IsInterface(t, receiver->cls)) return out;
    seen = fcDictNew(TC_, FC_KEY_STR);
    qNames = fcListNew(TC_); qArgs = fcListNew(TC_);
    fcListAdd(TC_, qNames, (void*)receiver->cls); fcListAdd(TC_, qArgs, receiver->args);
    while (head < qNames->count) {
        const char* name = (const char*)qNames->items[head];
        FcList* args = (FcList*)qArgs->items[head];
        FcInterfaceDecl* decl;
        FcDict* map;
        head++;
        if (!fcSetAdd(seen, name) || !(decl = (FcInterfaceDecl*)fcDictGet(&t->interfaces, name))) continue;
        map = MapFor(t, decl->typeParams, args);
        fcListAdd(TC_, out, fcEntry(t, decl, map, args));
        if (decl->baseRefs)
            for (k = 0; k < decl->baseRefs->count; k++) {
                FcTypeRef* b = (FcTypeRef*)decl->baseRefs->items[k];
                fcListAdd(TC_, qNames, (void*)NameOf(t, b));
                fcListAdd(TC_, qArgs, fcMapArgs(t, b->typeArgs, map));
            }
    }
    return out;
}

static FcTypeRef* fcFirstClassBase(FcTC* t, FcClassDecl* decl) {
    int k;
    if (!decl->baseRefs) return NULL;
    for (k = 0; k < decl->baseRefs->count; k++) if (fcDictHas(t->classes, NameOf(t, (FcTypeRef*)decl->baseRefs->items[k]))) return (FcTypeRef*)decl->baseRefs->items[k];
    return NULL;
}

/* Chain: the class and its base classes with their maps */
static FcList* Chain(FcTC* t, const FcST* receiver) {
    FcList* out = fcListNew(TC_);
    const char* name = receiver->cls;
    FcList* args = receiver->args;
    int guard;
    FcClassDecl* decl;
    for (guard = 0; guard < 64 && name != NULL && (decl = (FcClassDecl*)fcDictGet(t->classes, name)) != NULL; guard++) {
        FcDict* map = MapFor(t, decl->typeParams, args);
        FcTypeRef* baseRef;
        fcListAdd(TC_, out, fcEntry(t, decl, map, NULL));
        baseRef = fcFirstClassBase(t, decl);
        if (!baseRef) break;
        name = NameOf(t, baseRef);
        args = fcMapArgs(t, baseRef->typeArgs, map);
    }
    return out;
}

static const char* GenericName(FcTC* t, const char* name, int count) {
    const char* mangled = fcMangle(TC_, name, count);
    return fcDictHas(t->classes, mangled) || fcDictHas(&t->interfaces, mangled) ? mangled : name;
}

typedef struct FcTcKnown { FcTC* t; int count; } FcTcKnown;
static bool tcKnown(FcTC* t, const char* n) { return fcDictHas(t->classes, n) || fcDictHas(&t->interfaces, n); }
static bool kTcKnownMangled(void* self, const char* n) {
    FcTcKnown* k = (FcTcKnown*)self;
    return tcKnown(k->t, n) || (k->count > 0 && tcKnown(k->t, fcMangle(k->t->c, n, k->count)));
}

/* NameOf(TypeRef) */
static const char* NameOf(FcTC* t, const FcTypeRef* baseRef) {
    int count = baseRef->typeArgs ? baseRef->typeArgs->count : 0;
    FcTypeRef copy = *baseRef;
    FcTcKnown k;
    FcKnown kn;
    FcTcName* seen;
    const char* s;
    uint32_t h = 2166136261u ^ (uint32_t)count ^ (uint32_t)((uintptr_t)baseRef->namespaces >> 4);
    for (s = baseRef->baseName; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    if (!t->names) t->names = (FcTcName*)fcAlloc(TC_, TC_NAMES * sizeof *t->names);
    seen = &t->names[(h ^ (h >> 15)) & (TC_NAMES - 1)];
    if (seen->name && seen->namespaces == baseRef->namespaces && seen->count == count && streq0(seen->written, baseRef->baseName)) return seen->name;
    copy.baseName = PlainName(t, baseRef->baseName);
    k.t = t; k.count = count;
    kn.fn = kTcKnownMangled; kn.self = &k;
    seen->name = fcTrResolveBaseName(TC_, &copy, kn);
    if (count > 0) seen->name = GenericName(t, seen->name, count);
    seen->written = baseRef->baseName; seen->namespaces = baseRef->namespaces; seen->count = count;
    return seen->name;
}

static const FcST* AsBase(FcTC* t, const FcST* value, const char* baseName) {
    FcList* ic = InterfaceChain(t, value);
    FcList* chain;
    int i, k, j;
    for (i = 0; i < ic->count; i++) {
        FcChainEntry* e = (FcChainEntry*)ic->items[i];
        if (streq0(((FcInterfaceDecl*)e->decl)->name, baseName)) return stClassOf(TC_, baseName, e->args);
    }
    chain = Chain(t, value);
    for (i = 0; i < chain->count; i++) {
        FcChainEntry* e = (FcChainEntry*)chain->items[i];
        FcClassDecl* decl = (FcClassDecl*)e->decl;
        if (streq0(decl->name, baseName)) {
            FcList* args = NULL;
            if (e->map) { args = fcListNew(TC_); for (j = 0; j < decl->typeParams->count; j++) fcListAdd(TC_, args, fcDictGet(e->map, ((FcTypeParam*)decl->typeParams->items[j])->name)); }
            return stClassOf(TC_, decl->name, args);
        }
        if (decl->baseRefs)
            for (k = 0; k < decl->baseRefs->count; k++) {
                FcTypeRef* b = (FcTypeRef*)decl->baseRefs->items[k];
                FcList* args = fcMapArgs(t, b->typeArgs, e->map);
                const FcST* via;
                if (streq0(NameOf(t, b), baseName)) return stClassOf(TC_, baseName, args);
                if (IsInterface(t, NameOf(t, b)) && (via = AsBase(t, stClassOf(TC_, NameOf(t, b), args), baseName)) != NULL) return via;
            }
    }
    return NULL;
}

static FcMethodDecl* FindMethod(FcTC* t, const FcST* receiver, const char* name, int argc, FcDict** map);
static const FcST* ElementOf(FcTC* t, const FcST* iterable) {
    const FcST* b;
    FcMethodDecl* m;
    FcDict* map;
    if (iterable->kind == STK_Array) return iterable->element;
    if (iterable->kind == STK_String) return ST_CHAR;
    if (iterable->kind != STK_Class) return ST_DYNAMIC;
    if ((b = AsBase(t, iterable, "IEnumerable")) != NULL && b->args && b->args->count == 1) return (const FcST*)b->args->items[0];
    if (streq0(iterable->cls, "IEnumerable") && iterable->args && iterable->args->count == 1) return (const FcST*)iterable->args->items[0];
    if ((m = FindMethod(t, iterable, "GetEnumerator", 0, &map)) != NULL && m->returnType) {
        const FcST* enumerator = Declared(t, m->returnType, 0, map);
        if (enumerator && enumerator->kind == STK_Class) {
            FcDict* currentMap;
            FcMethodDecl* cur;
            if (streq0(enumerator->cls, "IEnumerator") && enumerator->args && enumerator->args->count == 1) return (const FcST*)enumerator->args->items[0];
            if ((b = AsBase(t, enumerator, "IEnumerator")) != NULL && b->args && b->args->count == 1) return (const FcST*)b->args->items[0];
            if ((cur = FindMethod(t, enumerator, "GetCurrent", 0, &currentMap)) != NULL && cur->returnType) {
                const FcST* d = Declared(t, cur->returnType, 0, currentMap);
                return d ? d : ST_DYNAMIC;
            }
        }
    }
    return ST_DYNAMIC;
}

static const char* EnumNamed(FcTC* t, const char* name) {
    const char* dot;
    if (fcDictHas(&t->enumNames, name)) return name;
    if (t->cls && (dot = strrchr(t->cls->name, '.')) != NULL && dot > t->cls->name) {
        const char* full = fcFmt(TC_, "%.*s.%s", (int)(dot - t->cls->name), t->cls->name, name);
        if (fcDictHas(&t->enumNames, full)) return full;
    }
    return NULL;
}
static const char* TypeParamRef(FcTC* t, const char* name) {
    int k;
    if (t->bodyTypeParams)
        for (k = 0; k < t->bodyTypeParams->count; k++) if (streq0(((FcTypeParam*)t->bodyTypeParams->items[k])->name, name)) return fcFmt(TC_, "$%d@", k);
    if (t->cls && t->cls->typeParams)
        for (k = 0; k < t->cls->typeParams->count; k++) if (streq0(((FcTypeParam*)t->cls->typeParams->items[k])->name, name)) return fcFmt(TC_, "$%d@%s", k, t->cls->name);
    return NULL;
}
static const FcST* FromName(FcTC* t, const char* name, FcDict* map) {
    void* sub;
    const char* plain;
    const char* e;
    const char* tp;
    if (map && fcDictTry(map, name, &sub)) return (const FcST*)sub;
    if (streq0(name, "int") || streq0(name, "byte")) return ST_INT;
    if (streq0(name, "word")) return ST_WORD;
    if (streq0(name, "float")) return ST_FLOAT;
    if (streq0(name, "bool")) return ST_BOOL;
    if (streq0(name, "char")) return ST_CHAR;
    if (streq0(name, "string")) return ST_STRING;
    if (streq0(name, "lambda")) return stLambdaOf(TC_, 0, NULL, NULL);
    if (streq0(name, "class")) return ST_OBJECT;
    if (streq0(name, "undefined")) return ST_UNDEFINED;
    if (streq0(name, "any")) return ST_ANY;
    /* (a type parameter in scope hides a class or an enum of the same name - `T` in `List<T>` next to a `class T`: SPEC 5.8) */
    if ((tp = TypeParamRef(t, name)) != NULL) { FcST* r = stCopy(TC_, ST_DYNAMIC); r->typeParam = tp; r->paramName = name; return r; }
    plain = PlainName(t, name);
    if (tcKnown(t, plain)) return stClassOf(TC_, plain, NULL);
    if ((e = EnumNamed(t, name)) != NULL) return stEnumOf(TC_, e);
    return ST_DYNAMIC;
}
static const FcST* SignatureName(FcTC* t, const char* name, const FcLambdaSignature* signature, FcDict* map);
static const FcST* SignatureParam(FcTC* t, const FcTypeRef* ref, FcDict* map);
static void CheckFrozenElement(FcTC* t, const FcTypeRef* type, const FcST* e);
static const FcST* DeclaredLambda(FcTC* t, const FcLambdaSignature* signature, FcDict* map) {
    unsigned refs = 0;
    FcList* ps;
    int i;
    if (signature == NULL) return stLambdaOf(TC_, 0, NULL, NULL);
    if (signature->isExpression) return FromName(t, "LambdaExpression", NULL);
    if (signature->isSelector) {
        FcST* r;
        if (signature->paramTypeNames->count == 1) {
            ps = fcListNew(TC_);
            fcListAdd(TC_, ps, (void*)SignatureName(t, (const char*)signature->paramTypeNames->items[0], signature, map));
            r = stCopy(TC_, stLambdaOf(TC_, 1, NULL, ps));
        } else r = stCopy(TC_, stLambdaOf(TC_, -1, NULL, NULL));
        r->selector = true;
        return r;
    }
    ps = fcListNew(TC_);   /* (a lambda type knows no `defined`: a parameter of `T` = `defined int` is an int that is defined) */
    for (i = 0; i < signature->paramTypeNames->count; i++) {
        const char* written = (const char*)signature->paramTypeNames->items[i];
        const char* name = fcStartsWith(written, "ref ") ? written + 4 : written;
        const FcTypeRef* ref = signature->paramTypes && i < signature->paramTypes->count ? (const FcTypeRef*)signature->paramTypes->items[i] : NULL;
        const FcST* param;
        if (ref != NULL) param = SignatureParam(t, ref, map);
        else {
            param = SignatureName(t, name, signature, map);
            /* `lambda<byte>`: a byte, as the parameter `(byte b)` is (raw, unitless) - not any int */
            if (streq0(name, "byte") && !(map && fcDictHas(map, name))) { FcST* r = stCopy(TC_, param); r->unit = FC_UNITLESS; r->unitIsDimension = false; r->raw = true; param = r; }
        }
        if (i < 32 && (ref != NULL ? ref->byRef : name != written)) refs |= 1u << i;
        fcListAdd(TC_, ps, (void*)stNoDa(TC_, param));
    }
    {
        /* (the result as a whole type - `List<int> lambda<int>`, `int[] lambda<string>`, a lambda type: as written, like a parameter type) */
        const FcST* ret = signature->returnType ? SignatureParam(t, signature->returnType, map) : signature->returnTypeName ? SignatureName(t, signature->returnTypeName, signature, map) : NULL;
        FcST* r = stCopy(TC_, stLambdaOf(TC_, signature->paramTypeNames->count, ret ? stNoDa(TC_, ret) : NULL, ps));
        const FcTypeRef* back = signature->returnType;
        const char* number = back ? (back->unit == NULL && back->arrayRank == 0 && back->pointerDepth == 0 ? back->baseName : NULL) : signature->returnTypeName;
        r->plainResult = number && (streq0(number, "int") || streq0(number, "float")) && !(map && fcDictHas(map, number));
        r->byteResult = number && streq0(number, "byte") && !(map && fcDictHas(map, number));
        r->writtenResult = back != NULL && (map == NULL || map->used == 0 || (back->lambdaSignature == NULL && back->typeArgs == NULL && !fcDictHas(map, back->baseName)));
        r->lambdaShape = true;
        r->refs = refs;
        return r;
    }
}
/* SignatureName: a name in a lambda type (`Inner lambda<Inner>`), resolved where the type stands - its namespace and the #usings, as Declared does for
 * every other type there; a type parameter in scope, a type argument (map), a primitive as FromName */
static const FcST* SignatureName(FcTC* t, const char* name, const FcLambdaSignature* signature, FcDict* map) {
    const FcST* result = FromName(t, name, map);
    if (result->kind == STK_Dynamic && !result->declaredAny && result->typeParam == NULL && signature->namespaces && signature->namespaces->count > 0) {
        FcTypeRef ref;
        const char* resolved;
        memset(&ref, 0, sizeof ref);
        ref.baseName = name; ref.bitWidth = FC_NULL_INT; ref.namespaces = signature->namespaces;
        resolved = NameOf(t, &ref);
        if (!streq0(resolved, name) && tcKnown(t, resolved)) result = stClassOf(TC_, resolved, NULL);
    }
    return result;
}
/* SignatureParam: a parameter type of a lambda type as written - Declared, as the parameter `(int x[])`, `(List<int> l)`, `(int[16] x)`,
 * `(int lambda<string> f)` is - except that a number without a unit written stays without a known unit, as `lambda<int>` always was */
static const FcST* SignatureParam(FcTC* t, const FcTypeRef* ref, FcDict* map) {
    /* (the element of an array as a type of its own, so that it keeps its width: `lambda<int[16][]>` is `(int[16] a[])`) */
    const FcTypeRef* element = ref;
    const FcST* result;
    int k;
    if (ref->arrayRank > 0) { FcTypeRef* e = (FcTypeRef*)fcAlloc(TC_, sizeof *e); *e = *ref; e->arrayRank = 0; element = e; }   /* (kept: FcST.lambdaRef) */
    if ((result = Declared(t, element, 0, map)) == NULL) return ST_DYNAMIC;
    if (stIsNumber(result) && !result->raw && ref->unit == NULL && !(map && fcDictHas(map, ref->baseName))) result = stWithUnit(TC_, result, NULL, false);
    if (ref->frozen && ref->arrayRank > 0) CheckFrozenElement(t, ref, result);
    for (k = 0; k < ref->arrayRank; k++) {   /* (not closed: a lambda type says only the element type) */
        bool number = k == 0 && stIsNumber(result) && !result->raw && !(map && fcDictHas(map, ref->baseName));
        int width = number ? stArrayBits(TC_, result, result->bits) : 0;
        result = stArrayOf(TC_, result);
        if (ref->frozen && k < ref->arrayRank - ref->plainRanks) ((FcST*)result)->frozen = true;
        if (width) { FcST* r = stCopy(TC_, result); r->argBits = width; result = r; }   /* (written `int[]`: numbers without a unit, as stOpenArray says it) */
    }
    return result;
}

static bool IsRawType(const FcTypeRef* type) {
    return type != NULL && type->pointerDepth == 0 && type->lambdaSignature == NULL
        && ((streq0(type->baseName, "int") && type->bitWidth == 8 && type->isUnsigned) || streq0(type->baseName, "word"));
}

/* WrittenTypeName: the name of a declared type where it stands - the own namespace before a global name of any kind, the #usings after it, over the
 * classes, the interfaces and the enums at once (TypeRef.ResolveBaseName), so that `Side` in `namespace Geo` is the enum `Geo.Side` as its full
 * name is; a type argument or a type parameter in scope keeps its name */
static bool kTcTypeOrEnum(void* self, const char* n) { FcTC* t = (FcTC*)self; return tcKnown(t, n) || fcDictHas(&t->enumNames, n); }
static const char* WrittenTypeName(FcTC* t, const FcTypeRef* type, FcDict* map) {
    FcKnown kn;
    const char* resolved;
    if (type->namespaces == NULL || type->namespaces->count == 0 || (type->typeArgs && type->typeArgs->count > 0) || (map && fcDictHas(map, type->baseName))
        || TypeParamRef(t, type->baseName) != NULL) return type->baseName;
    kn.fn = kTcTypeOrEnum; kn.self = t;
    resolved = fcTrResolveBaseName(TC_, type, kn);
    return kTcTypeOrEnum(t, resolved) ? resolved : type->baseName;
}
/* An array of these has its element type for good, whatever it was made with (SPEC 8.4.2): CheckArrayKeepsType */
static bool HoldsUndefinedAsObject(const FcST* type) { return type->kind == STK_Class || type->kind == STK_Object || type->kind == STK_String || type->kind == STK_Enum; }
static bool ClosedElementKind(const FcST* element) {
    return (element->kind == STK_Int || element->kind == STK_Float || element->kind == STK_Bool || element->kind == STK_Char) && !element->raw;
}
/* What a frozen array holds does not change either (docs/spec/FROZEN_ARRAYS.md 3) - said once for a written type */
static void CheckFrozenElement(FcTC* t, const FcTypeRef* type, const FcST* e) {
    const char* why = NULL;
    if (type->frozen <= 0) return;
    if (e->typeParam != NULL) why = TF(t, "'%s' may be a class whose objects change - a frozen array names its element type", type->baseName);
    else if (IsRawType(type)) why = TF(t, "a '%s' array is a buffer of raw memory, which can always be written", streq0(type->baseName, "word") ? "word" : "byte");
    else if (e->kind == STK_Object) why = "a 'class' may be any object, also one that changes";
    else if (e->kind == STK_Class && e->cls != NULL) {
        FcList* chain = fcDictHas(t->classes, e->cls) || fcDictHas(&t->interfaces, e->cls) ? Chain(t, e) : NULL;
        if (fcDictHas(&t->interfaces, e->cls) && !fcDictHas(t->classes, e->cls)) why = TF(t, "'%s' is an interface, its objects may change", S_(t, e));
        else if (chain && chain->count > 0 && !((FcClassDecl*)((FcChainEntry*)chain->items[0])->decl)->isFrozen)
            why = TF(t, "the objects of '%s' change: make it a frozen class ('frozen %s { ... }'), or take an 'IReadOnlyList<%s>'", S_(t, e), PlainName(t, e->cls), S_(t, e));
    }
    if (why == NULL || !fcSetAdd(&t->frozenSeen, (void*)type)) return;
    ReportError(t, TC_FrozenFieldCode, TF(t, "A frozen array holds only what does not change - numbers, texts, enums, frozen objects, lambdas, frozen arrays: %s", why), type->frozen);
}
static const FcST* Declared(FcTC* t, const FcTypeRef* type, int arrayRanks, FcDict* map) {
    const FcST* result;
    bool substituted;
    int i, ranks;
    if (type == NULL || fcTrIsInferred(type)) return NULL;
    if (type->pointerDepth > 0) return ST_DYNAMIC;
    result = streq0(type->baseName, "lambda") ? DeclaredLambda(t, type->lambdaSignature, map) : FromName(t, WrittenTypeName(t, type, map), map);
    if (result->kind == STK_Lambda && result->lambdaShape && type->lambdaSignature != NULL) { FcST* r = stCopy(TC_, result); r->lambdaRef = type; result = r; }   /* (the store check: lambdaStores) */
    if (result->kind == STK_Dynamic && !result->declaredAny && result->typeParam == NULL && type->namespaces && type->namespaces->count > 0) {
        const char* resolved = NameOf(t, type);
        if (!streq0(resolved, type->baseName) && tcKnown(t, resolved)) result = stClassOf(TC_, resolved, NULL);
    }
    if (type->typeArgs && type->typeArgs->count > 0 && result->kind == STK_Class) result = stClassOf(TC_, NameOf(t, type), fcMapArgs(t, type->typeArgs, map));
    substituted = map != NULL && fcDictHas(map, type->baseName);
    ranks = arrayRanks + type->arrayRank;
    if (stIsNumber(result) && (ranks == 0 || type->unit != NULL) && !(substituted && type->unit == NULL)) {
        if (type->unit == NULL) result = stWithUnit(TC_, result, FC_UNITLESS, false);
        else if (streq0(type->unit, "any")) { FcST* r = stCopy(TC_, result); r->anyUnit = true; result = r; }
        else if (fcStartsWith(type->unit, "any ")) result = stWithUnit(TC_, result, fcUParse(TC_, type->unit + 4), true);
        else result = stWithUnit(TC_, result, fcUParse(TC_, type->unit), false);
    }
    if (IsRawType(type)) { FcST* r = stCopy(TC_, result); r->unit = FC_UNITLESS; r->unitIsDimension = false; r->raw = true; result = r; }
    if (result->kind == STK_Int && streq0(type->baseName, "int") && (type->bitWidth == 32 || type->bitWidth == 64) && !type->isUnsigned) { FcST* r = stCopy(TC_, result); r->wide = type->bitWidth; result = r; }
    if ((result->kind == STK_Int || result->kind == STK_Float) && type->bitWidth != FC_NULL_INT && ranks == 0) { FcST* r = stCopy(TC_, result); r->bits = type->bitWidth & 0xFF; result = r; }
    /* (the `T[]` of `T` = `defined int` is an `int[]`: a defined array is no type argument; `undefined T`: the value may be undefined, whatever T is) */
    if (result->da && result->kind == STK_Array) {   /* (`T` = `defined int[]`: also of an `undefined T` the elements stay defined) */
        if (ranks > 0) result = stNoDa(TC_, result);
    } else if (result->da && (ranks > 0 || type->mayUndef)) { FcST* r = stCopy(TC_, result); r->da = false; r->nul = NUL_Unknown; result = r; }
    if (type->mayUndef && ranks == 0 && (stIsValueKind(result) || HoldsUndefinedAsObject(result) || result->typeParam != NULL)) result = stWithNull(TC_, result, NUL_MayBeUndefined);
    if (type->nonNull && (ranks == 0 || stIsValueKind(result))) result = stWithNull(TC_, result, NUL_Defined);
    if (type->frozen && ranks > 0) CheckFrozenElement(t, type, result);
    for (i = 0; i < ranks; i++) {
        result = stArrayOf(TC_, result);
        if (type->frozen && i < ((type->ofParam || type->plainRanks) ? type->arrayRank - type->plainRanks : ranks)) ((FcST*)result)->frozen = true;
        if (i == 0 && ClosedElementKind(result->element) && !substituted && !type->isUnsigned) {
            FcST* r = stCopy(TC_, result);
            r->closedArray = true;
            r->elemBits = type->bitWidth != FC_NULL_INT ? type->bitWidth : 0;
            result = r;
        }
    }
    return result;
}
static const FcST* DeclaredOrDynamic(FcTC* t, const FcTypeRef* type, int arrayRanks, FcDict* map) { const FcST* d = Declared(t, type, arrayRanks, map); return d ? d : ST_DYNAMIC; }

static const FcST* MayBeUndefined(FcTC* t, const FcST* type) { return stIsValueKind(type) && type->nul == NUL_Unknown ? stWithNull(TC_, type, NUL_MayBeUndefined) : type; }
/* An element read from an array (`a[i]`, the variable of a `foreach`): of a plain array it may be undefined, as a field `int f` may (owner, 23.12.2026:
 * "Undefined an defined sollte werfen, wenn ich mich nicht irre. Also sollten wir zumindest warnen"). Not of a defined array, of a `var` whose literal
 * counts as defined (its pin: reported when it flips, CheckAssignableAt), of a buffer - its bytes and words are never undefined -; not in a file that is
 * not checked (the prelude). Objects and strings: as for a field, nothing is said. */
static const FcST* ElementRead(FcTC* t, const FcST* array) {
    const FcST* e = array->element;
    if (e != NULL && e->typeParam != NULL && e->nul == NUL_Unknown && t->source > 0) return stWithNull(TC_, e, NUL_MayBeUndefined);   /* (an array of `T` is a plain one) */
    if (e == NULL || !stIsValueKind(e) || e->raw || e->kind == STK_Word || e->nul == NUL_Defined || t->source <= 0) return e;
    if (e->pin != NULL) return e->pin->flipped ? stWithNull(TC_, e, NUL_MayBeUndefined) : e;
    return MayBeUndefined(t, e);
}

/* An element read from a list or a dictionary (`list[i]`, `dict[k]`, the variable of a `foreach` over a list, the `Value` of an entry): a type argument is
 * never `defined`, so it may be undefined like the element of a plain array (owner, 23.12.2026, point 1 of four). NULL: another class. */
static bool HoldsElements(FcTC* t, const FcST* type) {
    static const char* const kinds[] = {"List", "IReadOnlyList", "Dictionary"};
    int i;
    if (type->kind != STK_Class || type->cls == NULL) return false;
    for (i = 0; i < 3; i++) if (streq0(type->cls, kinds[i]) || AsBase(t, type, kinds[i]) != NULL) return true;
    return false;
}
static const FcST* CollectionRead(FcTC* t, const FcST* collection, const FcST* element) {
    return element != NULL && t->source > 0 && HoldsElements(t, collection) ? MayBeUndefined(t, element) : element;
}

static void CheckRawUnit(FcTC* t, const FcTypeRef* type, const char* name, int line) {
    if (IsRawType(type) && type->unit != NULL)
        ReportError(t, TC_RawUnitCode, TF(t, "'%s' is a '%s': raw data without a unit - it cannot be declared in '%s' (use an int or a float for a quantity)", name, streq0(type->baseName, "word") ? "word" : "byte", type->unit), line);
}

static void CheckDefaultValue(FcTC* t, FcLambdaParam* p);
static const FcST* WithInitializerUnit(FcTC* t, const FcST* declared, const FcTypeRef* type, int arrayRanks, const FcST* init) {
    if (stIsNumber(declared) && !declared->raw && arrayRanks == 0 && type && type->unit == NULL && !declared->unitIsDimension) {
        if (stIsNumber(init) && init->unit) return stWithUnit(TC_, declared, init->unit, false);
        if (stIsDynamic(init) || stIsNumber(init)) return stWithUnit(TC_, declared, NULL, false);
    }
    return declared;
}
static bool IsConstantValue(FcExpr* e) {
    switch (e->kind) {
        case EK_LiteralExpr: return ((FcLiteralExpr*)e)->value.kind != VK_Undefined;
        case EK_UnaryExpr: return ((FcUnaryExpr*)e)->op == UOP_Negate && IsConstantValue(((FcUnaryExpr*)e)->operand);
        case EK_UnitCoerceExpr: return IsConstantValue(((FcUnitCoerceExpr*)e)->operand);
        default: return false;
    }
}
/* the unit of a literal (Value.Unit: the text the parser kept, NULL: unitless) */
static const FcU* fcLiteralUnit(FcTC* t, const FcValue* v) { (void)t; return v->unitv ? v->unitv : FC_UNITLESS; }
/* The type of a whole number written in the program: `int` - and in a program with a narrower `int` that does not hold it `int[64]` (SPEC 8.2.2: a literal is never
 * cut on its own). `negated`: the literal behind a `-`, whose value counts (`-2147483648` fits 32 bits). */
static const FcST* LiteralIntType(FcTC* t, const FcValue* v, bool negated) {
    const FcST* type = stWithUnit(TC_, ST_INT, fcLiteralUnit(t, v), false);
    FcST* wide;
    if (!fcLiteralIsWide(t->programIntWidth, v, negated)) return type;
    wide = stCopy(TC_, type);
    wide->wide = 64;
    return wide;
}
/* A decimal literal from 2^63 on is no `int`: no width of an `int` holds it, and it is never silently another number (SPEC 8.2.2). It is right behind a `-`
 * (`-9223372036854775808`), as the bits of a `word` and where a cast cuts it (`x$int`) - whoever sees that takes it off the list (BigLiteralFits), what is
 * left at the end is an error. `0xFFFFFFFFFFFFFFFF` is a bit pattern and not on the list. */
#define TC_BigLiteralCode "TC070"
typedef struct FcBigLiteral { const FcLiteralExpr* lit; int source, line; bool fits; } FcBigLiteral;
static void BigLiteral(FcTC* t, const FcLiteralExpr* lit) {
    FcBigLiteral* b;
    if (lit->value.kind != VK_Int || !lit->value.decimal || lit->value.i >= 0 || fcDictHas(&t->bigLiterals, lit)) return;
    b = (FcBigLiteral*)fcAlloc(TC_, sizeof *b);
    b->lit = lit; b->source = t->source; b->line = t->interpolationLine > 0 ? t->interpolationLine : lit->h.line; b->fits = false;
    fcDictPut(&t->bigLiterals, lit, b);
}
static void BigLiteralOf(FcTC* t, const FcExpr* e) { if (e != NULL && e->kind == EK_LiteralExpr) BigLiteral(t, (const FcLiteralExpr*)e); }   /* (what no Infer sees) */
/* `e` goes where its 64 bits are the value: a word, a cast that cuts; negated: the literal behind a `-` */
static void BigLiteralFits(FcTC* t, FcExpr* e, bool negated) {
    void* b;
    while (e != NULL && e->kind == EK_CatchExpr) e = ((FcCatchExpr*)e)->operand;
    if (e == NULL || e->kind != EK_LiteralExpr || (negated && ((FcLiteralExpr*)e)->value.i != INT64_MIN)) return;
    BigLiteral(t, (FcLiteralExpr*)e);
    if (fcDictTry(&t->bigLiterals, e, &b)) ((FcBigLiteral*)b)->fits = true;
}
static void ReportBigLiterals(FcTC* t) {
    int source = t->source;
    FC_DICT_EACH(&t->bigLiterals, entry) {
        const FcBigLiteral* b = (const FcBigLiteral*)entry->value;
        const char* unit = b->lit->value.unitv != NULL && !fcUIsUnitless(b->lit->value.unitv) ? fcUText(TC_, b->lit->value.unitv) : "";
        const char* text;
        if (b->fits || fcDictHas(t->rr->wordLiterals, b->lit)) continue;
        text = TF(t, "%llu", (unsigned long long)b->lit->value.i);
        t->source = b->source;
        ReportError(t, TC_BigLiteralCode, TF(t, "%s%s is larger than an 'int' of 64 bits can be (at most 9223372036854775807) - write '%s.0%s' for a float, '%s$word' for its bits as a 'word'",
            text, unit, text, unit, text), b->line);
    }
    t->source = source;
}
/* ---- a size that is known: longer than an array or a text of this program can be (SPEC 8.2.3) ----
 * The number of a `readonly` variable or a `static readonly` field with a constant value: looked at for sizes only. */
#define TC_TooLongCode "TC071"
typedef struct FcReadonlyValue { const char* name; double value; } FcReadonlyValue;
typedef struct FcTooLong { const char* text; int source, line; } FcTooLong;
static const FcST* Lookup(FcTC* t, const char* name);
static bool KnownField(FcTC* t, const char* className, const char* name, double* value) {
    const FcClassDecl* decl = (const FcClassDecl*)fcDictGet(t->classes, className);
    int i;
    if (decl != NULL) for (i = 0; i < decl->members->count; i++) {
        const FcFieldDecl* f = (const FcFieldDecl*)decl->members->items[i];
        double hi;
        if (f->h.kind != SK_FieldDecl || !streq0(f->name, name)) continue;
        return f->isStatic && f->isReadonly && f->arrayRanks->count == 0 && f->initializer != NULL && NumberRange(t, f->initializer, value, &hi, 20) && *value == hi;
    }
    return false;
}
static bool KnownValue(FcTC* t, FcExpr* e, double* value) {
    const FcReadonlyValue* v;
    if (e->kind == EK_IdentifierExpr) {
        const char* name = ((FcIdentifierExpr*)e)->name;
        int i;
        for (i = t->scopes->count - 1; i >= 0; i--) {
            void* type;
            if (!fcDictTry((FcDict*)t->scopes->items[i], name, &type)) continue;
            v = type != NULL ? (const FcReadonlyValue*)fcDictGet(&t->readonlyTypes, type) : NULL;
            if (v == NULL || !streq0(v->name, name)) return false;
            *value = v->value;
            return true;
        }
        return t->cls != NULL && KnownField(t, t->cls->name, name, value);
    }
    if (e->kind == EK_MemberExpr && ((FcMemberExpr*)e)->target->kind == EK_IdentifierExpr) {
        const char* cls = ((FcIdentifierExpr*)((FcMemberExpr*)e)->target)->name;
        int i;
        for (i = 0; i < t->scopes->count; i++) if (fcDictHas((FcDict*)t->scopes->items[i], cls)) return false;
        return KnownField(t, cls, ((FcMemberExpr*)e)->name, value);
    }
    return false;
}
/* `.length` of an array, a buffer or a text: an `int`, with `#arraywidth` an `int[32]`, `int[64]` where it is wider */
static const FcST* LengthType(FcTC* t) {
    const FcST* type = stWithUnit(TC_, ST_INT, FC_UNITLESS, false);
    FcST* wide;
    if (!TC_->arrayWide) return type;
    wide = stCopy(TC_, type);
    wide->wide = TC_->arrayWide;
    return wide;
}
/* the wider one of `int` and the setting counts: 64 bits go up to 2^48 - 1 (FIRE_LEN_LONG; a 32-bit system refuses more than 2^31 - 1 at run time) */
static double LongestArray(const FcTC* t) {
    int bits = t->programIntWidth <= 0 ? 64 : t->programIntWidth;
    if (TC_->arrayWide > bits) bits = TC_->arrayWide;
    return bits == 16 ? 32767.0 : bits == 32 ? 2147483647.0 : 281474976710655.0;
}
/* (kept until the end: an expression can be looked at more than once) */
static void TooLong(FcTC* t, const void* node, double count, const char* what, const char* unit, int line) {
    FcTooLong* l;
    const char* name;
    if (count <= LongestArray(t) || t->source < t->reportFrom || fcDictHas(&t->tooLong, node)) return;
    name = TF(t, count < 9.2e18 ? "%s of %.0f %s" : "%s of %g %s", what, count, unit);
    l = (FcTooLong*)fcAlloc(TC_, sizeof *l);
    l->source = t->source; l->line = line;
    if (count > 281474976710655.0) l->text = TF(t, "%s is longer than one can be (281474976710655)", name);
    else if (LongestArray(t) > 32767.0) l->text = TF(t, "%s is longer than this program allows (2147483647: lengths have 32 bits) - write '#arraywidth 64'", name);
    else l->text = TF(t, "%s is longer than this program allows (32767: int has 16 bits) - write '#arraywidth %d'", name, count <= 2147483647.0 ? 32 : 64);
    fcDictPut(&t->tooLong, node, l);
}
static void CheckKnownSize(FcTC* t, FcExpr* size, int line) {
    double lo, hi;
    bool known;
    if (size == NULL) return;
    t->sizeOnly = true;
    known = NumberRange(t, size, &lo, &hi, 0);
    t->sizeOnly = false;
    if (known && lo == hi) TooLong(t, size, lo, "An array", "elements", line);
}
static void CheckRankSizes(FcTC* t, const FcList* ranks, int line) {
    int i;
    if (ranks != NULL) for (i = 0; i < ranks->count; i++) CheckKnownSize(t, (FcExpr*)ranks->items[i], line);
}
/* `new Resource("f").Bytes()`, `.Text()`: the length of the file */
static void CheckResourceSize(FcTC* t, const FcCallExpr* call) {
    const FcMemberExpr* m = (const FcMemberExpr*)call->callee;
    const FcNewExpr* n;
    const FcExpr* id;   /* (the preprocessor put the number of the resource where its name was) */
    const char* name;
    size_t size = 0, k, units = 0;
    int64_t at;
    uint8_t* data;
    bool text;
    if (LongestArray(t) > 32767.0 || m->h.kind != EK_MemberExpr || m->target->kind != EK_NewExpr || (call->args != NULL && call->args->count > 0) || TC_->resourcePaths == NULL) return;
    n = (const FcNewExpr*)m->target;
    text = streq0(m->name, "Text");
    if ((!text && !streq0(m->name, "Bytes")) || !streq0(PlainName(t, n->classRef->baseName), "Resource") || n->args == NULL || n->args->count != 1) return;
    id = (const FcExpr*)n->args->items[0];
    if (id->kind != EK_LiteralExpr || ((const FcLiteralExpr*)id)->value.kind != VK_Int) return;
    at = ((const FcLiteralExpr*)id)->value.i - TC_->resourceBase;
    if (at < 0 || at >= TC_->resourcePaths->count) return;
    name = (const char*)TC_->resourceNames->items[at];
    data = fcResourceRead(TC_, (const char*)TC_->resourcePaths->items[at], &size);
    if (text && data != NULL) for (k = 0; k < size; k++) units += (data[k] & 0xC0) != 0x80 ? (data[k] >= 0xF0 ? 2 : 1) : 0;   /* (UTF-8 -> UTF-16) */
    if (text) TooLong(t, call, (double)units, TF(t, "The text of the resource '%s'", name), "characters", call->h.line);
    else TooLong(t, call, (double)size, TF(t, "The array of the resource '%s'", name), "elements", call->h.line);
    free(data);
}
static void ReportTooLong(FcTC* t) {
    int source = t->source;
    FC_DICT_EACH(&t->tooLong, entry) {
        const FcTooLong* l = (const FcTooLong*)entry->value;
        t->source = l->source;
        ReportError(t, TC_TooLongCode, l->text, l->line);
    }
    t->source = source;
}
static const FcST* LiteralType(FcTC* t, FcExpr* e) {
    if (e->kind == EK_LiteralExpr && ((FcLiteralExpr*)e)->value.kind == VK_Int) return LiteralIntType(t, &((FcLiteralExpr*)e)->value, false);
    if (e->kind == EK_LiteralExpr && ((FcLiteralExpr*)e)->value.kind == VK_Float) return stWithUnit(TC_, ST_FLOAT, fcLiteralUnit(t, &((FcLiteralExpr*)e)->value), false);
    if (e->kind == EK_UnaryExpr && ((FcUnaryExpr*)e)->op == UOP_Negate) return LiteralType(t, ((FcUnaryExpr*)e)->operand);
    if (e->kind == EK_UnitCoerceExpr && ((FcUnitCoerceExpr*)e)->targetUnitName) {
        const FcST* lt = LiteralType(t, ((FcUnitCoerceExpr*)e)->operand);
        if (stIsNumber(lt)) return stWithUnit(TC_, lt, fcUParse(TC_, ((FcUnitCoerceExpr*)e)->targetUnitName), false);
    }
    return ST_DYNAMIC;
}
static const FcST* FieldType(FcTC* t, FcFieldDecl* f, FcDict* map) {
    const FcST* declared = DeclaredOrDynamic(t, f->type, f->arrayRanks->count, map);
    const FcST* typed;
    if (f->initializer == NULL) return declared;
    typed = WithInitializerUnit(t, declared, f->type, f->arrayRanks->count, LiteralType(t, f->initializer));
    if (f->isStatic && f->isReadonly && f->arrayRanks->count == 0 && stIsValueKind(typed) && IsConstantValue(f->initializer)) typed = stWithNull(TC_, typed, NUL_Defined);
    return typed;
}

static const FcST* ThisClass(FcTC* t) {
    if (streq0(t->cls->name, "$array") && t->cls->typeParams && t->cls->typeParams->count == 1) {
        /* (`class extends T[]`: `this` is a `T[]`) */
        FcST* a = stCopy(TC_, ST_DYNAMIC);
        a->typeParam = "$0@$array"; a->paramName = ((FcTypeParam*)t->cls->typeParams->items[0])->name;
        return stArrayOf(TC_, a);
    }
    if (t->cls->ofInterface) {   /* (`class extends IFoo<T>`: a value of the interface) */
        FcList* args = NULL;
        int k;
        if (t->cls->typeParams && t->cls->typeParams->count > 0) {
            args = fcListNew(TC_);
            for (k = 0; k < t->cls->typeParams->count; k++) { FcST* a = stCopy(TC_, ST_DYNAMIC); a->typeParam = fcFmt(TC_, "$%d@%s", k, t->cls->name); a->paramName = ((FcTypeParam*)t->cls->typeParams->items[k])->name; fcListAdd(TC_, args, a); }
        }
        return stClassOf(TC_, t->cls->name + 1, args);
    }
    if (t->cls->name[0] == '$') return streq0(t->cls->name, "$array") ? stArrayOf(TC_, ST_DYNAMIC) : FromName(t, t->cls->name + 1, NULL);
    if (t->cls->typeParams && t->cls->typeParams->count > 0 && !t->inLambda) {
        FcList* args = fcListNew(TC_);
        int k;
        for (k = 0; k < t->cls->typeParams->count; k++) { FcST* a = stCopy(TC_, ST_DYNAMIC); a->typeParam = fcFmt(TC_, "$%d@%s", k, t->cls->name); a->paramName = ((FcTypeParam*)t->cls->typeParams->items[k])->name; fcListAdd(TC_, args, a); }
        return stClassOf(TC_, t->cls->name, args);
    }
    return stClassOf(TC_, t->cls->name, NULL);
}

static void ReportPendingVars(FcTC* t, FcDict* scope);
static void Push(FcTC* t) { fcListAdd(TC_, t->scopes, fcDictNew(TC_, FC_KEY_STR)); }
static void Pop(FcTC* t) {
    ReportPendingVars(t, (FcDict*)t->scopes->items[t->scopes->count - 1]);
    PinFinish(t, (FcDict*)t->scopes->items[t->scopes->count - 1], false);
    t->scopes->count--;
    if (t->localTypes->count > t->scopes->count) t->localTypes->count = t->scopes->count;
}
static void ReportUntypedVar(FcTC* t, const char* name, int line, const char* why) {
    if (Strict(t))
        Report(t, TC_UntypedVarCode, TF(t, "The type of '%s' cannot be derived: %s - give it a type ('int %s = ...'), or 'any %s = ...' if every kind of value is meant", name, why, name, name), line);
    else
        Report(t, TC_UntypedVarCode, TF(t, "'%s' has no type: %s. It becomes 'any' - nothing about it is checked, every use is looked up at run time and it takes the wide values of the native backend. Give it a type ('int %s = ...'), or write 'any %s = ...' if that is really meant", name, why, name, name), line);
}
static void ReportPendingVars(FcTC* t, FcDict* scope) {
    FcList* keys = fcListNew(TC_);
    int i;
    FC_DICT_EACH(&t->pendingVars, e) if (((FcPendingVar*)e->value)->scope == scope) fcListAdd(TC_, keys, (void*)e->key);
    for (i = 0; i < keys->count; i++) {
        FcPendingVar* pv = (FcPendingVar*)fcDictGet(&t->pendingVars, keys->items[i]);
        int previous = t->source;
        fcDictRemove(&t->pendingVars, keys->items[i]);
        t->source = pv->source;
        ReportUntypedVar(t, pv->name, pv->line, TF(t, "'var %s = undefined' says nothing about its type, and no assignment gives it one", pv->name));
        t->source = previous;
    }
}
static const char* fcPendingKey(FcTC* t, FcDict* scope, const char* name) { return fcFmt(TC_, "%p\x01%s", (void*)scope, name); }

static void Declare(FcTC* t, const char* name, const FcST* type) {
    fcDictPut((FcDict*)t->scopes->items[t->scopes->count - 1], name, (void*)type);
    if (t->localTypes->count == t->scopes->count) {
        fcDictRemove((FcDict*)t->localTypes->items[t->localTypes->count - 1], name);
        fcDictRemove((FcDict*)t->localTypes->items[t->localTypes->count - 1], TF(t, "\x02%s", name));
    }
}

static void NoteCallFull(FcTC* t, FcExpr* call, const char* key, FcList* parameters, FcList* argParams, FcList* args, FcList* argExprs, FcMethodDecl* target);
static bool fcDeriveDefined(void);
static void Derive(FcTC* t, FcResolveResult* resolved);
static void SettleResumes(FcTC* t, FcResolveResult* rr);
static void NoteReturn(FcTC* t, FcExpr* value, const FcST* type);
static FcDict* PlainParams(FcTC* t, FcList* parameters, FcBlockStmt* body);
static void NoteFieldWrite(FcTC* t, FcExpr* target, const char* name, FcExpr* value, const FcST* type);
static bool IsFieldRef(FcTC* t, FcIdentifierExpr* id);
static const char* MethodKey(FcTC* t, const char* name, int count);
static const char* CtorKey(FcTC* t, const char* cls, int count);
typedef struct FcReturns FcReturns;
static FcReturns* fcReturnsNew(FcTC* t, FcList* notes, bool ends);

/* DeclareLocalType: a local declared with int/float/bool, a class, an interface or a type parameter (scope -1: the innermost) */
static void DeclareLocalType(FcTC* t, const char* name, FcTypeRef* type, int scope) {
    if (scope < 0) scope = t->scopes->count - 1;
    while (t->localTypes->count <= scope) fcListAdd(TC_, t->localTypes, fcDictNew(TC_, FC_KEY_STR));
    fcDictPut((FcDict*)t->localTypes->items[scope], name, type);
}
static FcTypeRef* fcTcTypeRef(FcTC* t, const char* name, int bitWidth) {
    FcTypeRef* r = (FcTypeRef*)fcAlloc(TC_, sizeof *r);
    r->baseName = name;
    r->bitWidth = bitWidth;
    return r;
}
/* NoteReceiverTypeArgs: a receiver of a class with typed specializations whose type arguments are plain value types or string (`List<int>`) */
static void NoteReceiverTypeArgs(FcTC* t, FcExpr* at, const FcST* receiver) {
    FcBuf b = {0};
    int i, k;
    if (receiver->kind != STK_Class || receiver->cls == NULL || !receiver->args || receiver->args->count == 0) return;
    if (!t->specializedClasses) {
        t->specializedClasses = fcDictNew(TC_, FC_KEY_STR);
        FC_DICT_EACH(t->classes, e) {
            FcClassDecl* cd = (FcClassDecl*)e->value;
            for (k = 0; k < cd->members->count; k++) {
                FcStmt* m = (FcStmt*)cd->members->items[k];
                if (m->kind == SK_MethodDecl && ((FcMethodDecl*)m)->specialization != NULL) { fcSetAdd(t->specializedClasses, cd->name); break; }
            }
        }
    }
    if (!fcDictHas(t->specializedClasses, receiver->cls)) return;
    fcBufStr(&b, "");
    for (i = 0; i < receiver->args->count; i++) {
        const FcST* a = (const FcST*)receiver->args->items[i];
        bool plain = a->wide == 0 && !a->unitIsDimension && a->unit != NULL && fcUIsUnitless(a->unit);   /* (not `int : any`, nor a unit only the run time knows) */
        const char* text = a->kind == STK_Int && plain ? "int" : a->kind == STK_Float && plain ? "float" : a->kind == STK_Bool ? "bool" : a->kind == STK_Char ? "char"
            : a->kind == STK_String ? "string" : NULL;
        if (!text) { fcBufFree(&b); return; }
        if (i) fcBufChar(&b, '|');
        fcBufStr(&b, text);
    }
    fcDictPut(t->rr->receiverTypeArgs, at, (void*)fcBufDone(TC_, &b));
}

/* GuardTypeOf */
static FcTypeRef* GuardTypeOf(FcTC* t, const FcST* type) {
    switch (type->kind) {
        case STK_Int: return type->raw ? NULL : fcTcTypeRef(t, "int", type->wide == 0 ? FC_NULL_INT : type->wide);
        case STK_Float: return fcTcTypeRef(t, "float", FC_NULL_INT);
        case STK_Bool: return fcTcTypeRef(t, "bool", FC_NULL_INT);
        case STK_Class: {
            FcClassDecl* decl;
            FcInterfaceDecl* iface;
            if (type->args != NULL || type->cls == NULL) return NULL;
            if ((decl = (FcClassDecl*)fcDictGet(t->classes, type->cls)) != NULL) return decl->typeParams && decl->typeParams->count > 0 ? NULL : fcTcTypeRef(t, type->cls, FC_NULL_INT);
            if ((iface = (FcInterfaceDecl*)fcDictGet(&t->interfaces, type->cls)) != NULL) return iface->typeParams && iface->typeParams->count > 0 ? NULL : fcTcTypeRef(t, type->cls, FC_NULL_INT);
            return NULL;
        }
        case STK_Enum: return type->cls ? fcTcTypeRef(t, type->cls, FC_NULL_INT) : NULL;
        default: return NULL;
    }
}
/* LocalType: the declaration of a local variable, if it was declared with a type that is checked */
static FcTypeRef* LocalType(FcTC* t, const char* name) {
    int i;
    for (i = t->scopes->count - 1; i >= 0; i--)
        if (fcDictHas((FcDict*)t->scopes->items[i], name)) return i < t->localTypes->count ? (FcTypeRef*)fcDictGet((FcDict*)t->localTypes->items[i], name) : NULL;
    return NULL;
}
/* A parameter in its scope: what is stored into it is checked like what goes into a local declared with its type (`p = a` in the body, `value = a` in a setter,
 * a `ref T`), and an `any` needs a cast in lax mode too - DECISIONS "Lücken der Typisierung" */
static void DeclareParam(FcTC* t, FcLambdaParam* p, FcTypeRef* type) {
    if (type != NULL && type->arrayRank == 0 && type->pointerDepth == 0 && p->arrayRanks->count == 0) DeclareLocalType(t, p->name, type, -1);
    DeclareLocalType(t, TF(t, "\x01%s", p->name), (FcTypeRef*)p, -1);
}
static FcLambdaParam* ParamOf(FcTC* t, const char* name) {   /* NULL: `name` is no parameter here */
    int i;
    for (i = t->scopes->count - 1; i >= 0; i--)
        if (fcDictHas((FcDict*)t->scopes->items[i], name)) return i < t->localTypes->count ? (FcLambdaParam*)fcDictGet((FcDict*)t->localTypes->items[i], TF(t, "\x01%s", name)) : NULL;
    return NULL;
}
/* a variable declared as a plain `int` or by `var`, without a value or with a literal (NoteDeclaration): the message of a store into an `int[N]` names its declaration */
static const FcVarDeclStmt* PlainVarOf(FcTC* t, const char* name) {
    int i;
    for (i = t->scopes->count - 1; i >= 0; i--)
        if (fcDictHas((FcDict*)t->scopes->items[i], name)) return i < t->localTypes->count ? (const FcVarDeclStmt*)fcDictGet((FcDict*)t->localTypes->items[i], TF(t, "\x02%s", name)) : NULL;
    return NULL;
}
static void NoteDeclaration(FcTC* t, FcVarDeclStmt* v, const FcST* type) {
    if (type->kind != STK_Int || type->raw || type->bits || type->wide || v->isGenerated || v->isPattern || v->arrayRanks->count > 0) return;
    if (v->initializer != NULL && v->initializer->kind != EK_LiteralExpr && v->initializer->kind != EK_UnaryExpr) return;
    DeclareLocalType(t, TF(t, "\x02%s", v->name), (FcTypeRef*)v, -1);
}
/* the type of a variable declared as a pointer (`byte* p`; under the name `*p`), NULL: no pointer with a type of its own */
static void DeclarePointerType(FcTC* t, const char* name, FcTypeRef* type) { DeclareLocalType(t, TF(t, "*%s", name), type, -1); }
static FcTypeRef* PointerType(FcTC* t, const char* name) {
    int i;
    for (i = t->scopes->count - 1; i >= 0; i--)
        if (fcDictHas((FcDict*)t->scopes->items[i], name)) return i < t->localTypes->count ? (FcTypeRef*)fcDictGet((FcDict*)t->localTypes->items[i], TF(t, "*%s", name)) : NULL;
    return NULL;
}
static bool DerivesFrom(FcTC* t, const char* derived, const char* baseName);
/* The type arguments of a class the static type does not prove (D10): the target fixes one (`List<int>`) where the value's is `any` or not known - a
 * variable declared `List` or `List<any>` may hold the raw form, which is no `List<int>` (DECISIONS Nachtrag 19.12.2026): the check at run time decides. */
static bool fcTypeArgsUnproven(FcTC* t, const FcST* value, const FcST* target);
/* ... an array as the type argument: its numbers may have a unit that is not known here, its elements may be of a class whose type arguments are not proven */
static bool ArrayArgUnproven(FcTC* t, const FcST* have, const FcST* want) {
    while (have->kind == STK_Array && want->kind == STK_Array && have->element != NULL && want->element != NULL) {
        if (ArrayUnitOpen(have) && stIsNumber(want->element) && !want->element->anyUnit) return true;
        have = have->element; want = want->element;
        if (want->kind == STK_Class) return fcTypeArgsUnproven(t, have, want);
    }
    return false;
}
static bool fcTypeArgsUnproven(FcTC* t, const FcST* value, const FcST* target) {
    const FcST* view;
    int i;
    if (target->args == NULL || value->kind != STK_Class || value->cls == NULL || target->cls == NULL) return false;
    view = streq0(value->cls, target->cls) ? value : AsBase(t, value, target->cls);
    for (i = 0; i < target->args->count; i++) {
        const FcST* want = (const FcST*)target->args->items[i];
        const FcST* have = view && view->args && i < view->args->count ? (const FcST*)view->args->items[i] : ST_DYNAMIC;
        if (stIsDynamic(want) && want->typeParam == NULL) continue;
        if (stIsDynamic(have) && have->typeParam == NULL) return true;
        /* (inferred from a number whose unit is not known here: the object has the unit the value had) */
        if (UnitOpen(have) && stIsNumber(want) && !want->anyUnit && want->unit != NULL) return true;
        if (want->kind == STK_Class && fcTypeArgsUnproven(t, have, want)) return true;
        if (want->kind == STK_Array && ArrayArgUnproven(t, have, want)) return true;
    }
    return false;
}
static bool fcGuardNeeded(FcTC* t, const FcST* value, const FcST* target) {
    switch (target->kind) {
        case STK_Int: return (value->kind != STK_Int && !(target->raw && value->kind == STK_Word)) || CutsWide(t, value, target);
        case STK_Float: return value->kind != STK_Float && value->kind != STK_Int;
        case STK_Bool: return value->kind != STK_Bool;
        case STK_Char: return value->kind != STK_Char;   /* (TYPING 4.5: a char takes only a char) */
        case STK_Class: return value->kind != STK_Class || !DerivesFrom(t, value->cls, target->cls) || fcTypeArgsUnproven(t, value, target);
        case STK_Enum: return value->kind != STK_Enum || !streq0(value->cls, target->cls);
        case STK_Dynamic: return target->typeParam != NULL && (!streq0(value->typeParam, target->typeParam) || value->computed);
        case STK_String: return value->kind != STK_String;
        default: return false;
    }
}
static void fcPutGuard(FcTC* t, FcExpr* valueExpr, FcTypeRef* type, const char* what) {
    FcLocalGuard* g = (FcLocalGuard*)fcAlloc(TC_, sizeof *g);
    g->type = type; g->what = what; g->aliveOnly = false; g->computed = false; g->unitless = false; g->whole = false; g->native = NULL; g->atRead = false;
    fcDictPut(t->rr->localGuards, valueExpr, g);
}
/* GuardLocalValue: a value going into a local declared `target` that its static type does not prove - checked at run time (LocalGuards) */
/* A value of a class the static type proves going into a declaration of a class (SPEC 2.5): it may be a destroyed object - which is the DestroyedException,
 * like `x is of Dog`; a new object and `this` are alive. */
static void fcPutAliveGuard(FcTC* t, FcExpr* valueExpr, const FcST* value, const FcST* target, FcTypeRef* type, const char* what) {
    FcLocalGuard* g;
    void* there;
    if (target->kind != STK_Class || value->kind != STK_Class || valueExpr->kind == EK_NewExpr || valueExpr->kind == EK_ThisExpr) return;
    if (fcDictTry(t->rr->localGuards, valueExpr, &there) && (((FcLocalGuard*)there)->native != NULL || ((FcLocalGuard*)there)->atRead)) return;   /* (the result of a native: its own check sees a destroyed object too) */
    g = (FcLocalGuard*)fcAlloc(TC_, sizeof *g);
    g->type = type; g->what = what; g->aliveOnly = true; g->computed = false; g->unitless = false; g->whole = false; g->native = NULL; g->atRead = false;
    fcDictPut(t->rr->localGuards, valueExpr, g);
}
/* undefined - or a value that may be - into a `T`: with a `defined` type argument that is the exception (not into an `undefined T`) */
static bool UndefinedIntoParam(const FcST* value, const FcST* target) {
    return stIsDynamic(target) && target->typeParam != NULL && target->nul != NUL_MayBeUndefined && (value->kind == STK_Undefined || value->nul == NUL_MayBeUndefined);
}
static void GuardLocalValue(FcTC* t, FcExpr* valueExpr, const FcST* value, const FcST* target, FcTypeRef* type, const char* name) {
    bool undefinedChecked = (type->nonNull && (value->nul != NUL_Defined || value->da)) || UndefinedIntoParam(value, target);
    if (value->kind == STK_Undefined && !undefinedChecked) return;
    if (undefinedChecked || fcGuardNeeded(t, value, target)) fcPutGuard(t, valueExpr, type, TF(t, ParamOf(t, name) != NULL ? "Parameter '%s'" : "Variable '%s'", name));
    else if (ParamOf(t, name) == NULL) fcPutAliveGuard(t, valueExpr, value, target, type, TF(t, "Variable '%s'", name));
}
/* GuardValue: like GuardLocalValue, for another declared target (a return value) */
static void GuardValue(FcTC* t, FcExpr* valueExpr, const FcST* value, const FcST* target, FcTypeRef* type, const char* what) {
    bool undef = UndefinedIntoParam(value, target);
    if ((value->kind == STK_Undefined && !undef) || type == t->averageRef) return;   /* (an average is the float it was computed as) */
    if (t->source <= 0 && type->mayUndef) return;   /* (what the prelude hands out as `undefined T` was a `T` when it came in: Channel.Receive, Dictionary.Get) */
    if (undef || fcGuardNeeded(t, value, target)) {
        FcTypeRef* g = type;
        if (target->kind == STK_String && type->nonNull) { g = (FcTypeRef*)fcAlloc(TC_, sizeof *g); *g = *type; g->nonNull = false; }
        fcPutGuard(t, valueExpr, g, what);
        if (type == t->computedRef) ((FcLocalGuard*)fcDictGet(t->rr->localGuards, valueExpr))->computed = true;
    }
    else fcPutAliveGuard(t, valueExpr, value, target, type, what);
}

static const FcST* FindMember(FcTC* t, const FcST* receiver, const char* name);
static const FcST* Lookup(FcTC* t, const char* name) {
    int i;
    const FcST* member;
    for (i = t->scopes->count - 1; i >= 0; i--) {
        void* v;
        if (fcDictTry((FcDict*)t->scopes->items[i], name, &v)) {
            /* (a `var` whose pin flipped: the state a loop or a branch put back is the one of before the flip) */
            const FcST* s = (const FcST*)v;
            if (s != NULL && s->pin != NULL && s->pin->flipped) {
                if (!s->pin->array && stIsValueKind(s) && s->nul != NUL_MayBeUndefined && s->nul != NUL_Defined) return stWithNull(TC_, s, NUL_MayBeUndefined);
                if (s->pin->array && s->kind == STK_Array && s->element != NULL && s->element->pin == s->pin && s->element->nul == NUL_Inferred) {
                    FcST* plain = stCopy(TC_, s);
                    plain->element = stWithNull(TC_, s->element, NUL_Unknown);
                    return plain;
                }
            }
            return s;
        }
    }
    if (t->cls != NULL && (member = FindMember(t, ThisClass(t), name)) != NULL) return member;
    return ST_DYNAMIC;
}
static bool Checked(int declared) { return declared > 0; }

/* ---- Two private fields of one name, one in a class and one in a class derived from it (owner, 29.12.2026: allowed as long as they can be told apart, with a
 * warning). They are two fields: the derived class's gets a name of its own behind the type checker (`n` of `Shop.Till` is `Shop_Till_n`: at run time a field
 * is found by its name) - only the code of its class uses it, and there the type of the receiver is known. A receiver of `any` finds the base class's. */
static FcFieldDecl* PrivateFieldOf(const FcClassDecl* decl, const char* name) {
    int k;
    for (k = 0; k < decl->members->count; k++) {
        FcFieldDecl* f = (FcFieldDecl*)decl->members->items[k];
        if (f->h.kind == SK_FieldDecl && !f->isStatic && f->access == ACC_Private && streq0(f->name, name)) return f;
    }
    return NULL;
}
static FcList* Chain(FcTC* t, const FcST* receiver);
static void NoteTwins(FcTC* t) {
    fcDictInit(TC_, &t->twins, FC_KEY_PTR);
    t->twinUses = fcListNew(TC_);
    FC_DICT_EACH(t->classes, e) {
        FcClassDecl* decl = (FcClassDecl*)e->value;
        FcList* chain;
        int i, k;
        if (!decl->baseRefs || decl->baseRefs->count == 0) continue;
        chain = Chain(t, stClassOf(TC_, decl->name, NULL));
        for (k = 0; k < decl->members->count && chain->count > 1; k++) {
            FcFieldDecl* f = (FcFieldDecl*)decl->members->items[k];
            if (f->h.kind != SK_FieldDecl || f->isStatic || f->access != ACC_Private || fcStartsWith(f->name, "_Auto")) continue;
            for (i = 1; i < chain->count; i++) {
                FcBuf b = {0};
                const char* p;
                if (!PrivateFieldOf((FcClassDecl*)((FcChainEntry*)chain->items[i])->decl, f->name)) continue;
                for (p = decl->name; *p; p++) fcBufChar(&b, *p == '.' ? '_' : *p);
                fcDictPut(&t->twins, f, (void*)TF(t, "%s_%s", fcBufDone(TC_, &b), f->name));
                break;
            }
        }
    }
}
/* Is this private field of `decl` out of sight here, and a base class has one of the name that the code here may mean? (`b.n` in the code of the base class) */
static bool TwinHidden(FcTC* t, const FcClassDecl* decl, const FcFieldDecl* f) {
    return fcDictHas(&t->twins, f) && !(t->cls != NULL && streq0(t->cls->name, decl->name));
}
/* A use of `*name` on an object of this type: the name of the field it means */
static void NoteTwinUse(FcTC* t, const FcST* receiver, const char** name) {
    FcList* chain;
    int i;
    FcFieldDecl* f;
    if (fcDictCount(&t->twins) == 0 || receiver == NULL || receiver->kind != STK_Class || receiver->cls == NULL || t->cls == NULL) return;
    chain = Chain(t, receiver);
    for (i = 0; i < chain->count; i++) {
        const FcClassDecl* decl = (const FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        if ((f = PrivateFieldOf(decl, *name)) == NULL || TwinHidden(t, decl, f)) continue;
        if (fcDictHas(&t->twins, f)) { fcListAdd(TC_, t->twinUses, (void*)name); fcListAdd(TC_, t->twinUses, fcDictGet(&t->twins, f)); }
        return;
    }
}
static const FcST* FindMember(FcTC* t, const FcST* receiver, const char* name) {
    FcList* ic = InterfaceChain(t, receiver);
    FcList* chain;
    int i, k;
    for (i = 0; i < ic->count; i++) {
        FcChainEntry* e = (FcChainEntry*)ic->items[i];
        FcInterfaceDecl* iface = (FcInterfaceDecl*)e->decl;
        if (iface->properties)
            for (k = 0; k < iface->properties->count; k++) {
                FcInterfacePropertySig* sig = (FcInterfacePropertySig*)iface->properties->items[k];
                if (streq0(sig->name, name)) return DeclaredOrDynamic(t, sig->type, 0, e->map);
            }
    }
    chain = Chain(t, receiver);
    for (i = 0; i < chain->count; i++) {
        FcChainEntry* e = (FcChainEntry*)chain->items[i];
        FcClassDecl* decl = (FcClassDecl*)e->decl;
        for (k = 0; k < decl->members->count; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            if (m->kind == SK_FieldDecl && streq0(((FcFieldDecl*)m)->name, name) && !TwinHidden(t, decl, (FcFieldDecl*)m))
                return Checked(m->source) || (t->source > 0 && streq0(decl->name, "KeyValuePair") && streq0(name, "Value")) ? MayBeUndefined(t, FieldType(t, (FcFieldDecl*)m, e->map)) : FieldType(t, (FcFieldDecl*)m, e->map);
            if (m->kind == SK_PropertyDecl && streq0(((FcPropertyDecl*)m)->name, name)) {
                const FcST* d = DeclaredOrDynamic(t, ((FcPropertyDecl*)m)->type, 0, e->map);
                return Checked(m->source) ? MayBeUndefined(t, d) : d;
            }
        }
    }
    return NULL;
}
static const FcST* FindMemberOf(FcTC* t, const char* className, const char* name) { return FindMember(t, stClassOf(TC_, className, NULL), name); }
/* the member 'name' of receiver is a property, as FindMember finds it (TC037: an assignment to it calls its setter) */
static bool IsPropertyMember(FcTC* t, const FcST* receiver, const char* name) {
    FcList* ic;
    FcList* chain;
    int i, k;
    if (receiver == NULL || receiver->kind != STK_Class) return false;
    ic = InterfaceChain(t, receiver);
    for (i = 0; i < ic->count; i++) {
        FcInterfaceDecl* iface = (FcInterfaceDecl*)((FcChainEntry*)ic->items[i])->decl;
        if (iface->properties)
            for (k = 0; k < iface->properties->count; k++) if (streq0(((FcInterfacePropertySig*)iface->properties->items[k])->name, name)) return true;
    }
    chain = Chain(t, receiver);
    for (i = 0; i < chain->count; i++) {
        FcClassDecl* decl = (FcClassDecl*)((FcChainEntry*)chain->items[i])->decl;
        for (k = 0; k < decl->members->count; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            if (m->kind == SK_FieldDecl && streq0(((FcFieldDecl*)m)->name, name)) return false;
            if (m->kind == SK_PropertyDecl && streq0(((FcPropertyDecl*)m)->name, name)) return true;
        }
    }
    return false;
}

static bool Fits(FcList* parameters, int argc) {
    int required = 0, i;
    for (i = 0; i < parameters->count; i++) if (((FcLambdaParam*)parameters->items[i])->defaultValue == NULL) required++;
    return argc <= parameters->count && argc >= required;
}
static FcMethodDecl* fcSigMethod(FcTC* t, FcInterfaceMethodSig* sig) {
    FcBlockStmt* body = FC_NEW(TC_, FcBlockStmt, .h = {SK_BlockStmt, 0, sig->line}, .statements = fcListNew(TC_));
    return FC_NEW(TC_, FcMethodDecl, .h = {SK_MethodDecl, 0, sig->line}, .returnType = sig->returnType, .name = sig->name, .params = sig->params, .body = body);
}

/* The methods `name` of `class extends IFoo` for a receiver of the type of an interface (`ic`: its InterfaceChain): those of the nearest interface that has one
 * with this number of arguments (argc -1: with any number). The type parameters have the names of the interface's: the maps of the chain. */
static FcList* InterfaceExtensionMethods(FcTC* t, FcList* ic, const char* name, int argc, FcDict** map) {
    FcList* found = fcListNew(TC_);
    int i, k;
    for (i = 0; i < ic->count && found->count == 0; i++) {
        FcChainEntry* e = (FcChainEntry*)ic->items[i];
        FcClassDecl* ext = (FcClassDecl*)fcDictGet(t->classes, fcFmt(TC_, "$%s", ((FcInterfaceDecl*)e->decl)->name));
        if (ext == NULL || !ext->ofInterface) continue;
        for (k = 0; k < ext->members->count; k++) {
            FcStmt* s = (FcStmt*)ext->members->items[k];
            if (s->kind == SK_MethodDecl && streq0(((FcMethodDecl*)s)->name, name) && (argc < 0 || Fits(((FcMethodDecl*)s)->params, argc))) fcListAdd(TC_, found, s);
        }
        if (map) *map = e->map;
    }
    return found;
}

static FcMethodDecl* FindMethod(FcTC* t, const FcST* receiver, const char* name, int argc, FcDict** map) {
    FcList* chain;
    int i, k;
    *map = NULL;
    if (receiver->cls != NULL && fcDictHas(&t->interfaces, receiver->cls)) {
        FcList* ic = InterfaceChain(t, receiver);
        FcInterfaceMethodSig* found = NULL;
        FcDict* foundMap = NULL;
        int count = 0;
        for (i = 0; i < ic->count; i++) {
            FcChainEntry* e = (FcChainEntry*)ic->items[i];
            FcInterfaceDecl* iface = (FcInterfaceDecl*)e->decl;
            for (k = 0; k < iface->methods->count; k++) {
                FcInterfaceMethodSig* s = (FcInterfaceMethodSig*)iface->methods->items[k];
                if (streq0(s->name, name) && Fits(s->params, argc)) { if (count == 0) { found = s; foundMap = e->map; } count++; }
            }
        }
        if (count == 0) {
            FcList* ext = InterfaceExtensionMethods(t, ic, name, argc, map);
            if (ext->count == 1) return (FcMethodDecl*)ext->items[0];
        }
        if (count != 1) { *map = NULL; return NULL; }
        *map = foundMap;
        return fcSigMethod(t, found);
    }
    chain = Chain(t, receiver);
    for (i = 0; i < chain->count; i++) {
        FcChainEntry* e = (FcChainEntry*)chain->items[i];
        FcClassDecl* decl = (FcClassDecl*)e->decl;
        int named = 0, fitting = 0;
        FcMethodDecl* fit = NULL;
        for (k = 0; k < decl->members->count; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            if (m->kind != SK_MethodDecl || !streq0(((FcMethodDecl*)m)->name, name)) continue;
            named++;
            if (Fits(((FcMethodDecl*)m)->params, argc)) { fitting++; fit = (FcMethodDecl*)m; }
        }
        if (named == 0) continue;
        if (fitting != 1) return NULL;
        *map = e->map;
        return fit;
    }
    return NULL;
}

typedef struct FcCand { FcMethodDecl* method; FcDict* map; } FcCand;
static FcCand* fcCand(FcTC* t, FcMethodDecl* m, FcDict* map) { FcCand* c = (FcCand*)fcAlloc(TC_, sizeof *c); c->method = m; c->map = map; return c; }

static bool fcHasTypeParamNamed(FcList* tps, const char* name) {
    int i;
    if (!tps) return false;
    for (i = 0; i < tps->count; i++) if (streq0(((FcTypeParam*)tps->items[i])->name, name)) return true;
    return false;
}
static bool kTcKnownOrEnum(void* self, const char* n) { return tcKnown((FcTC*)self, n) || fcDictHas(&((FcTC*)self)->enumNames, n); }
/* The key of a parameter type for matching overloads and overrides: its full type (fcSigOfParam, SPEC 5.4.3) - a class, an interface or an enum by
 * its fully qualified name (`Point` in its namespace and `Geo.Point` outside are one type - an override that spells it differently is no other
 * overload), an array with its element type, a generic class with its type arguments, a lambda type with its signature, a number with its unit;
 * "" for one that takes every value */
typedef struct FcSigSelfT { FcTC* t; FcMethodDecl* m; } FcSigSelfT;
static const char* fcSigResolveT(void* self, const FcTypeRef* ty) {
    FcTC* t = ((FcSigSelfT*)self)->t;
    FcKnown kn;
    if (ty->typeArgs && ty->typeArgs->count > 0) return NameOf(t, ty);
    kn.fn = kTcKnownOrEnum; kn.self = t;
    return fcTrResolveBaseName(TC_, ty, kn);
}
static bool fcSigTypeParamT(void* self, const FcTypeRef* ty) {
    FcSigSelfT* x = (FcSigSelfT*)self;
    FcKnown kn;
    if (x->m && fcHasTypeParamNamed(x->m->typeParams, ty->baseName)) return true;
    kn.fn = kTcKnownOrEnum; kn.self = x->t;
    return !kTcKnownOrEnum(x->t, fcTrResolveBaseName(x->t->c, ty, kn));   /* (no class, interface or enum: a type parameter of the class) */
}
static const char* ParamSig(FcTC* t, FcLambdaParam* p, FcMethodDecl* m, bool rt) {
    FcSigSelfT self;
    FcSigCtx x;
    self.t = t; self.m = m;
    x.c = TC_; x.resolve = fcSigResolveT; x.isTypeParam = fcSigTypeParamT; x.self = &self;
    return fcSigOfParam(&x, p, rt);
}
static bool ParamMentionsTypeParam(FcTC* t, FcLambdaParam* p, FcMethodDecl* m) {
    FcSigSelfT self;
    FcSigCtx x;
    self.t = t; self.m = m;
    x.c = TC_; x.resolve = fcSigResolveT; x.isTypeParam = fcSigTypeParamT; x.self = &self;
    return p->type != NULL && fcSigMentionsTypeParam(&x, p->type, 0);
}
static const char* OverloadKey(FcTC* t, FcLambdaParam* p, FcMethodDecl* m) {
    FcTypeRef* ty = p->type;
    const char* sig;
    FcKnown kn;
    if (ty == NULL || fcTrIsInferred(ty) || (streq0(ty->baseName, "any") && p->arrayRanks->count == 0 && ty->arrayRank == 0)) return "";   /* (`any a[]` is an array) */
    if (fcHasTypeParamNamed(m->typeParams, ty->baseName) && ty->typeArgs == NULL && p->arrayRanks->count == 0 && ty->arrayRank == 0) return "";
    sig = ParamSig(t, p, m, true);
    if (!streq0(sig, "any")) return sig;
    kn.fn = kTcKnownOrEnum; kn.self = t;
    return fcTrResolveBaseName(TC_, ty, kn);   /* (a type parameter of the class: its name, as before) */
}
static bool OverridesStatic(FcTC* t, FcMethodDecl* derived, FcMethodDecl* baseMethod) {
    int i;
    if (derived->params->count != baseMethod->params->count) return false;
    for (i = 0; i < derived->params->count; i++) {
        const char* a = OverloadKey(t, (FcLambdaParam*)derived->params->items[i], derived);
        const char* b = OverloadKey(t, (FcLambdaParam*)baseMethod->params->items[i], baseMethod);
        /* (a type that names a type parameter - `List<T>`, `T a[]`: `$` - is replaced by whatever stands there, `List<int>`, as before) */
        if (!(streq0(a, b) || !a[0] || !b[0] || strchr(a, '$') || strchr(b, '$'))) return false;
    }
    return true;
}

static FcList* FindMethods(FcTC* t, const FcST* receiver, const char* name, int argc) {
    FcList* found = fcListNew(TC_);
    FcList* seen;
    FcList* chain;
    int i, k, j;
    if (receiver->cls != NULL && fcDictHas(&t->interfaces, receiver->cls)) {
        FcList* ic = InterfaceChain(t, receiver);
        for (i = 0; i < ic->count; i++) {
            FcChainEntry* e = (FcChainEntry*)ic->items[i];
            FcInterfaceDecl* iface = (FcInterfaceDecl*)e->decl;
            for (k = 0; k < iface->methods->count; k++) {
                FcInterfaceMethodSig* s = (FcInterfaceMethodSig*)iface->methods->items[k];
                if (streq0(s->name, name) && Fits(s->params, argc)) fcListAdd(TC_, found, fcCand(t, fcSigMethod(t, s), e->map));
            }
        }
        if (found->count == 0) {
            FcDict* map = NULL;
            FcList* ext = InterfaceExtensionMethods(t, ic, name, argc, &map);
            for (i = 0; i < ext->count; i++) fcListAdd(TC_, found, fcCand(t, (FcMethodDecl*)ext->items[i], map));
        }
        return found;
    }
    seen = fcListNew(TC_);
    chain = Chain(t, receiver);
    for (i = 0; i < chain->count; i++) {
        FcChainEntry* e = (FcChainEntry*)chain->items[i];
        FcClassDecl* decl = (FcClassDecl*)e->decl;
        FcList* named = fcListNew(TC_);
        FcList* fitting = fcListNew(TC_);
        for (k = 0; k < decl->members->count; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            if (m->kind == SK_MethodDecl && streq0(((FcMethodDecl*)m)->name, name)) fcListAdd(TC_, named, m);
        }
        for (k = 0; k < named->count; k++) {
            FcMethodDecl* m = (FcMethodDecl*)named->items[k];
            bool overridden = false;
            if (!Fits(m->params, argc)) continue;
            for (j = 0; j < seen->count && !overridden; j++) if (OverridesStatic(t, (FcMethodDecl*)seen->items[j], m)) overridden = true;
            if (!overridden) fcListAdd(TC_, fitting, m);
        }
        /* OrderBy(m => m.Params.Count == argc ? 0 : 1).ThenBy(m => m.Params.Count): a stable sort */
        for (k = 1; k < fitting->count; k++)
            for (j = k; j > 0; j--) {
                FcMethodDecl* a = (FcMethodDecl*)fitting->items[j - 1];
                FcMethodDecl* b = (FcMethodDecl*)fitting->items[j];
                int ka = a->params->count == argc ? 0 : 1, kb = b->params->count == argc ? 0 : 1;
                if (ka < kb || (ka == kb && a->params->count <= b->params->count)) break;
                fitting->items[j - 1] = b; fitting->items[j] = a;
            }
        for (k = 0; k < fitting->count; k++) fcListAdd(TC_, found, fcCand(t, (FcMethodDecl*)fitting->items[k], e->map));
        for (k = 0; k < named->count; k++) fcListAdd(TC_, seen, named->items[k]);
    }
    return found;
}

/* (eight times the scores of before 22.12.2026, so that the full types rank between them: FIRE_OV_* of fire_rt.h, the VM and the generated code score alike) */
#define OV_AnyScore 80
#define OV_GenericScore 160
#define OV_ObjectScore 120
#define OV_InterfaceScore 240
#define OV_ClassExact 8000
#define OV_ClassStep 8
#define OV_ExactKind 8000
#define OV_IntToFloat 7200
#define OV_IntToWord 7600
#define OV_UndefinedScore 8
#define TC_NoMatch (-1)
#define TC_Unknown (-2)

static int ClassDistance(FcTC* t, const char* derived, const char* baseName) {
    const char* name = derived;
    int d;
    for (d = 0; d < 64 && name != NULL; d++) {
        FcClassDecl* decl;
        FcTypeRef* b;
        if (streq0(name, baseName)) return d;
        if (!(decl = (FcClassDecl*)fcDictGet(t->classes, name))) return -1;
        b = fcFirstClassBase(t, decl);
        name = b ? NameOf(t, b) : NULL;
    }
    return -1;
}
static bool Implements(FcTC* t, const char* className, const char* iface) {
    const char* name = className;
    int d, k;
    FcClassDecl* decl;
    for (d = 0; d < 64 && name != NULL && (decl = (FcClassDecl*)fcDictGet(t->classes, name)) != NULL; d++) {
        FcTypeRef* b;
        if (decl->baseRefs)
            for (k = 0; k < decl->baseRefs->count; k++) {
                const char* n = NameOf(t, (FcTypeRef*)decl->baseRefs->items[k]);
                if (streq0(n, iface) || (IsInterface(t, n) && fcListHasStr(InterfaceClosure(t, n), iface))) return true;
            }
        b = fcFirstClassBase(t, decl);
        name = b ? NameOf(t, b) : NULL;
    }
    return false;
}
/* ---- the full type of a parameter in the choice (SPEC 5.4.3, docs/spec/ARRAY_OVERLOADS.md): the kind decides as before, then the type relation
 * (TypeFitsAt) - an array by its element type, a generic class by its type arguments, a lambda by its types, a number by its unit. The run time
 * scores the same (vmScore, OverloadScoreExpr): OV_Loose for the parameter that takes every one of the kind (`any a[]` given a typed array, `generic
 * List`, `lambda`), OV_OfParam for one whose type names a type parameter (`T a[]`, `List<T>`, `bool lambda<T>`), OV_Literal for an array literal that
 * takes the type of its parameter (`F([1, 2])` into `float a[]`). */
#define OV_Loose (OV_ExactKind - 4)
#define OV_OfParam (OV_ExactKind - 5)
#define OV_Literal 7200
#define OV_UnitOther 1      /* a number in another unit of the dimension, or where only the dimension is declared */
#define OV_UnitAny 2        /* a number where `: any` is declared */
#define OV_UnitPlain 3      /* a number with a unit where none is declared (the parameter's check refuses it) */
static bool StOpenDeep(const FcST* x, int depth) {
    if (x == NULL || depth > 16) return true;
    if (stIsDynamic(x) || x->typeParam != NULL) return true;
    if (x->kind == STK_Array) return StOpenDeep(x->element, depth + 1);
    return false;
}
/* the literal `e` goes into an array of the element type of `w` as a declaration would type it (LiteralFits, LiteralValuesFit - without their messages) */
static bool LiteralFitsQuiet(FcTC* t, FcExpr* e, const FcST* v, const FcST* w, int depth) {
    FcList* els;
    const FcST* we;
    int i;
    if (e == NULL || e->kind != EK_ArrayLiteralExpr || w == NULL || w->kind != STK_Array || depth > 16) return false;
    we = w->element;
    if (we == NULL || RelOpen(we)) return true;
    els = ((FcArrayLiteralExpr*)e)->elements;
    for (i = 0; i < els->count; i++) {
        FcExpr* x = (FcExpr*)els->items[i];
        const FcST* xt;
        if (x->kind == EK_ArrayLiteralExpr && we->kind == STK_Array) {
            if (!LiteralFitsQuiet(t, x, v && v->kind == STK_Array ? v->element : NULL, we, depth + 1)) return false;
            continue;
        }
        xt = (const FcST*)fcDictGet(&t->numberTypes, x);
        if (xt == NULL) xt = (const FcST*)fcDictGet(&t->exprTypes, x);
        if (xt == NULL) xt = v && v->kind == STK_Array && v->element ? v->element : ST_DYNAMIC;
        if (xt->kind == STK_Undefined || RelOpen(xt)) continue;
        if (we->kind == STK_Array) { if (!TypeFits(t, xt, we)) return false; continue; }
        if (LiteralElementIsNoText(xt, we)) return false;
        if (IsValueOrText(we) || we->kind == STK_Word) { if (NumberWhy(t, xt, we, x) != NULL || !TypeFitsAt(t, xt, we, REL_VALUE, 0, NULL)) return false; continue; }
        if (TypeFits(t, xt, we)) continue;
        /* (an object that may be one of the element's class - its static type is a base class or an interface: the run time says, as for a single method) */
        if (xt->kind == STK_Class && we->kind == STK_Class && xt->cls && we->cls
            && (ClassDistance(t, we->cls, xt->cls) >= 0 || fcDictHas(&t->interfaces, xt->cls) || fcDictHas(&t->interfaces, we->cls))) continue;
        return false;
    }
    return true;
}
/* an array where a typed array is declared */
static int ArrayScore(FcTC* t, const FcST* arg, const FcST* declared, FcLambdaParam* p, FcMethodDecl* m) {
    FcExpr* e = t->ovExpr;
    bool literal = e != NULL && e->kind == EK_ArrayLiteralExpr;
    if (ParamMentionsTypeParam(t, p, m)) return OV_OfParam;
    if (declared->element == NULL || RelOpen(declared->element))   /* (`any a[]`: every array - one without an element type exactly) */
        return arg->element != NULL && !StOpenDeep(arg->element, 0) && !(literal && !arg->closedArray) ? OV_Loose : OV_ExactKind;
    if (literal) {
        /* (a literal is typed by the checker: its own type exactly, else the type of the parameter when each element fits) */
        bool own = arg->element != NULL && !StOpenDeep(arg->element, 0) && ((FcArrayLiteralExpr*)e)->elements->count > 0 && TypeFits(t, arg, declared)
            && !(declared->closedArray && declared->elemBits != 0) && !(declared->element->raw) && !(stIsNumber(declared->element) && p->type && p->type->unit != NULL);
        if (own) return OV_ExactKind;
        if (!LiteralFitsQuiet(t, e, arg, declared, 0)) return TC_NoMatch;
        t->ovLitGuess = true;
        return OV_Literal;
    }
    if (arg->element == NULL || StOpenDeep(arg->element, 0)) { t->ovGuess = true; return OV_ExactKind; }
    if (!TypeFits(t, arg, declared)) return e == NULL && !arg->closedArray ? OV_ExactKind : TC_NoMatch;   /* (no expression known - an operator's operand: as before) */
    if (arg->closedArray && declared->closedArray && arg->elemBits != declared->elemBits) return TC_NoMatch;   /* (`int[8] a[]` is no `int a[]`) */
    if (!arg->closedArray && declared->closedArray && declared->elemBits != 0) return OV_ExactKind - 1;   /* (`var a = [1]` is an `int[]`: `int a[]` ranks before `int[8] a[]`) */
    return OV_ExactKind;
}
/* the unit of a number for a number parameter: what is taken off its score (-1: it does not fit) */
static int UnitPenalty(FcTC* t, const FcST* arg, const FcST* declared, FcLambdaParam* p) {
    const FcU* from = arg->unit;
    const FcU* to = declared->unit;
    if (!stIsNumber(arg) && arg->kind != STK_Word) return 0;
    if (p->type == NULL || p->type->unit == NULL) return from != NULL && !fcUIsUnitless(from) ? OV_UnitPlain : 0;
    if (declared->anyUnit || to == NULL) return OV_UnitAny;
    if (from == NULL) { t->ovGuess = true; return OV_UnitOther; }
    if (declared->unitIsDimension) return fcUCompatible(from, to) ? OV_UnitOther : -1;
    if (fcUEquals(from, to)) return 0;
    if ((fcUIsUnitless(from) && to->u.unitlessConverter != NULL) || (fcUIsUnitless(to) && from->u.unitlessConverter != NULL)) return OV_UnitOther;
    return fcUCompatible(from, to) ? OV_UnitOther : -1;
}
static int WithUnit(FcTC* t, int score, const FcST* arg, const FcST* declared, FcLambdaParam* p) {
    int penalty;
    if (score < 0) return score;
    penalty = UnitPenalty(t, arg, declared, p);
    return penalty < 0 ? TC_NoMatch : score - penalty;
}
static bool IsRefVariable(const FcExpr* e);
static const FcST* RefVariableType(FcTC* t, const FcST* given, const FcExpr* ae);
static bool RefFits(FcTC* t, const FcST* given, const FcST* declared, const FcExpr* ae, const char** why);
static int StaticScore(FcTC* t, const FcST* arg, FcLambdaParam* p, FcMethodDecl* m, FcDict* map) {
    const char* key;
    const FcST* declared;
    if (p->byRef) {   /* (a variable of another type is no argument of this one: no candidate) */
        const char* why;
        const FcST* given;
        bool generic = p->type != NULL && p->type->typeArgs == NULL && (fcHasTypeParamNamed(m->typeParams, p->type->baseName) || (map && fcDictHas(map, p->type->baseName)));
        if (!IsRefVariable(t->ovExpr)) return TC_NoMatch;   /* (a value is no variable) */
        if (generic && fcHasTypeParamNamed(m->typeParams, p->type->baseName) && p->arrayRanks->count == 0 && p->type->arrayRank == 0) return OV_GenericScore;
        given = RefVariableType(t, arg, t->ovExpr);
        declared = Declared(t, p->type, p->arrayRanks->count, map);
        if (!RefFits(t, given, declared, t->ovExpr, &why)) return TC_NoMatch;
        if (declared == NULL || (declared->declaredAny && declared->typeParam == NULL)) return generic ? OV_GenericScore : OV_AnyScore;
        if (generic) return OV_GenericScore;
        if (given == NULL || (stIsDynamic(given) && given->typeParam == NULL)) return TC_Unknown;   /* (an `any` variable: its value decides at run time) */
        /* (exactly its type: behind the same type without `ref`, before everything that converts - ovRefScore of the run time) */
        if (declared->kind == STK_Int || declared->kind == STK_Float) { int s = WithUnit(t, OV_ExactKind, given, declared, p); return s > 0 ? s - 1 : s; }
        return OV_ExactKind - 1;
    }
    key = OverloadKey(t, p, m);
    if (!key[0]) {
        bool generic = (p->type != NULL && fcHasTypeParamNamed(m->typeParams, p->type->baseName)) || (p->type != NULL && map && fcDictHas(map, p->type->baseName));
        return arg->kind == STK_Undefined ? OV_UndefinedScore : generic ? OV_GenericScore : OV_AnyScore;
    }
    if (arg->kind == STK_Undefined) return OV_UndefinedScore;
    if (stIsDynamic(arg)) return TC_Unknown;
    declared = Declared(t, p->type, p->arrayRanks->count, map);
    if (declared == NULL || stIsDynamic(declared)) return arg->kind == STK_Undefined ? OV_UndefinedScore : OV_GenericScore;
    switch (declared->kind) {
        case STK_Bool: case STK_Char: case STK_String:
            return arg->kind == declared->kind ? OV_ExactKind : TC_NoMatch;
        case STK_Int: return WithUnit(t, arg->kind == STK_Int ? OV_ExactKind : TC_NoMatch, arg, declared, p);
        case STK_Lambda: {
            bool shaped = declared->lambdaShape && p->type != NULL && p->type->lambdaSignature != NULL && !p->type->lambdaSignature->isSelector;
            int i;
            if (arg->kind != STK_Lambda) return TC_NoMatch;
            if (!shaped) return p->type != NULL && p->type->lambdaSignature != NULL ? OV_ExactKind : OV_Loose;   /* (`lambda f`: every lambda) */
            if (arg->paramCount >= 0 && declared->paramCount >= 0 && arg->paramCount != declared->paramCount) return TC_NoMatch;
            if (ParamMentionsTypeParam(t, p, m)) return OV_OfParam;
            {   /* (a literal's untyped `ref x` takes its type from the overload) */
                bool loose = t->refLoose, fits;
                t->refLoose = t->ovExpr != NULL && t->ovExpr->kind == EK_LambdaExpr;
                fits = TypeFits(t, arg, declared);
                t->refLoose = loose;
                if (!fits) return TC_NoMatch;
            }
            /* (a lambda whose own types are not all known - `x => x > 0` - fits every lambda type of its number of parameters) */
            {
                bool guess = false;
                if (arg->paramCount < 0 || (declared->paramCount > 0 && arg->params == NULL)) guess = true;
                else if (arg->params) for (i = 0; i < arg->params->count; i++) if (RelOpen((const FcST*)arg->params->items[i])) guess = true;
                if (guess && t->ovExpr != NULL && t->ovExpr->kind == EK_LambdaExpr) t->ovLitGuess = true;
                else if (guess) t->ovGuess = true;
            }
            return OV_ExactKind;
        }
        case STK_Array: return arg->kind == STK_Array ? ArrayScore(t, arg, declared, p, m) : TC_NoMatch;
        case STK_Float: return WithUnit(t, arg->kind == STK_Float ? OV_ExactKind : arg->kind == STK_Int ? OV_IntToFloat : TC_NoMatch, arg, declared, p);
        case STK_Word: return arg->kind == STK_Word ? OV_ExactKind : arg->kind == STK_Int ? OV_IntToWord : TC_NoMatch;
        /* (`class` takes an object, an array and a buffer - TYPING 2; the run time scores them the same: vmScore, OverloadScoreExpr) */
        case STK_Object: return arg->kind == STK_Class || arg->kind == STK_Object || arg->kind == STK_Array ? OV_ObjectScore : TC_NoMatch;
        /* (an enum is a type of its own: its values go into a parameter of that very enum, an int into none - SPEC 5.4.3) */
        case STK_Enum: return arg->kind == STK_Enum && streq0(arg->cls, declared->cls) ? OV_ExactKind : TC_NoMatch;
        case STK_Class: {
            int distance, score;
            bool typed = p->type != NULL && ((p->type->typeArgs && p->type->typeArgs->count > 0) || p->type->anyArgs);
            if (arg->kind == STK_Object) return TC_Unknown;
            if (arg->kind == STK_Array && IsEnumerableName(t, declared->cls)) return OV_InterfaceScore;
            if (arg->kind != STK_Class || arg->cls == NULL || declared->cls == NULL) return TC_NoMatch;
            if (fcDictHas(&t->interfaces, declared->cls))
                score = Implements(t, arg->cls, declared->cls) || (IsInterface(t, arg->cls) && fcListHasStr(InterfaceClosure(t, arg->cls), declared->cls)) ? OV_InterfaceScore
                    : fcDictHas(&t->interfaces, arg->cls) ? TC_Unknown : TC_NoMatch;
            else {
                distance = ClassDistance(t, arg->cls, declared->cls);
                if (distance >= 0) score = OV_ClassExact - OV_ClassStep * distance;
                else return ClassDistance(t, declared->cls, arg->cls) >= 0 || fcDictHas(&t->interfaces, arg->cls) ? TC_Unknown : TC_NoMatch;
            }
            if (score < 0 || !typed) return score;
            /* (with type arguments: the relation says whether the object's fit - invariant, an interface by its declared variance; `generic X` takes
             * every one and ranks behind each `X<...>`, a type that names a type parameter behind that) */
            if (p->type->anyArgs) return score - (OV_ExactKind - OV_Loose);
            if (ParamMentionsTypeParam(t, p, m)) return score - (OV_ExactKind - OV_OfParam);
            if (!TypeFits(t, arg, declared)) return TC_NoMatch;
            if (score == OV_InterfaceScore) return score;
            {   /* (the raw form - an object whose type arguments are not known here: the run time says) */
                const FcST* view = RelSameName(t, arg->cls, declared->cls) ? arg : AsBase(t, arg, declared->cls);
                if (view == NULL || view->args == NULL) t->ovGuess = true;
            }
            return score;
        }
        default: return OV_AnyScore;
    }
}
static FcCand* PickOverload(FcTC* t, FcList* candidates, FcList* args) {
    int best = -1, c, i, fitting = 0, bestLit = -1, tieLit = -1;
    long long bestScore = LLONG_MIN;
    bool unknown = false, bestGuess = false;
    FcExpr* savedExpr = t->ovExpr;
    t->ovAmbiguous = false;
    t->ovLiteralArg = -1;
    for (c = 0; c < candidates->count; c++) {
        FcCand* cand = (FcCand*)candidates->items[c];
        long long total = 0;
        bool fits = true, guess = false;
        int lit = -1;
        for (i = 0; i < args->count && i < cand->method->params->count; i++) {
            int score;
            t->ovExpr = t->ovExprs && i < t->ovExprs->count ? (FcExpr*)t->ovExprs->items[i] : NULL;
            t->ovGuess = false; t->ovLitGuess = false;
            score = StaticScore(t, (const FcST*)args->items[i], (FcLambdaParam*)cand->method->params->items[i], cand->method, cand->map);
            if (score == TC_NoMatch) { fits = false; break; }
            if (score == TC_Unknown) { unknown = true; fits = false; break; }
            if (t->ovGuess) guess = true;
            if (t->ovLitGuess && lit < 0) lit = i;
            total += score;
        }
        if (!fits) continue;
        fitting++;
        if (total > bestScore) { best = c; bestScore = total; bestGuess = guess; bestLit = lit; tieLit = -1; }
        else if (total == bestScore && lit >= 0 && bestLit >= 0) tieLit = lit;
    }
    t->ovExpr = savedExpr;
    t->ovGuess = false; t->ovLitGuess = false;
    if (unknown || best < 0) return NULL;
    /* (a literal without a type of its own fits two candidates alike - nothing says which is meant, neither here nor at run time: TC056) */
    if (tieLit >= 0) { t->ovLiteralArg = tieLit; return NULL; }
    /* (the best one fits only as far as the static types say, and another candidate takes the arguments too: the values decide at run time) */
    if (bestGuess && fitting > 1) { t->ovAmbiguous = true; return NULL; }
    return (FcCand*)candidates->items[best];
}

/* Assumptions: what the choice assumes of each argument (Bytecode.Overloads.Holds); NULL when the choice depends on more than that.
 * candidates: FcMethodDecl*, owners: the ClassDecl* of each */
static FcList* Assumptions(FcTC* t, FcList* candidates, FcList* owners, FcList* args) {
    FcList* result = fcListNew(TC_);
    int i, c;
    for (i = 0; i < args->count; i++) {
        bool allLoose = true;
        const FcST* a = (const FcST*)args->items[i];
        const char* r = NULL;
        for (c = 0; c < candidates->count; c++) {
            FcMethodDecl* m = (FcMethodDecl*)candidates->items[c];
            FcClassDecl* owner = (FcClassDecl*)owners->items[c];
            FcLambdaParam* p;
            int tpi;
            if (i >= m->params->count) continue;
            p = (FcLambdaParam*)m->params->items[i];
            if (p->byRef || p->type == NULL || fcTrIsInferred(p->type) || streq0(p->type->baseName, "any")) continue;
            if (owner->typeParams) { int k; for (k = 0; k < owner->typeParams->count; k++) if (streq0(((FcTypeParam*)owner->typeParams->items[k])->name, p->type->baseName)) return NULL; }
            tpi = -1;
            if (m->typeParams) { int k; for (k = 0; k < m->typeParams->count; k++) if (streq0(((FcTypeParam*)m->typeParams->items[k])->name, p->type->baseName)) { tpi = k; break; } }
            if (tpi >= 0) {
                if (((FcTypeParam*)m->typeParams->items[tpi])->constraintGroups->count > 0) return NULL;
                continue;
            }
            allLoose = false;
        }
        switch (a->kind) {
            case STK_Undefined: r = "u"; break;
            case STK_Int: r = "k:int"; break;
            case STK_Float: r = "k:float"; break;
            case STK_Bool: r = "k:bool"; break;
            case STK_Char: r = "k:char"; break;
            case STK_String: r = "k:string"; break;
            case STK_Lambda: r = "k:lambda"; break;
            case STK_Array: r = "k:array"; break;
            case STK_Object: r = "k:class"; break;
            case STK_Word: r = "k:word"; break;
            case STK_Enum: if (a->cls) { r = TF(t, "e:%s", a->cls); break; } r = allLoose ? "" : NULL; break;
            case STK_Class: if (a->cls) { r = TF(t, "%s%s", fcDictHas(&t->interfaces, a->cls) ? "i:" : "c:", a->cls); break; } /* FALLTHROUGH */
            default: r = allLoose ? "" : NULL; break;
        }
        if (r == NULL) return NULL;
        fcListAdd(TC_, result, (void*)r);
    }
    return result;
}
/* the hint of an overload (gen/selectors.c reads it): the parts separated by U+001F */
static const char* fcOverloadHintFormat(FcTC* t, const char* declaringClass, const char* method, int ordinal, int paramCount, int argc, FcList* assumptions) {
    FcBuf b = {0};
    int i;
    fcBufFmt(&b, "%s\x1f%s\x1f%d\x1f%d\x1f%d", declaringClass, method, ordinal, paramCount, argc);
    for (i = 0; i < assumptions->count; i++) { fcBufChar(&b, '\x1f'); fcBufStr(&b, (const char*)assumptions->items[i]); }
    return fcBufDone(TC_, &b);
}
/* DerivedKeepOverloads */
static bool DerivedKeepOverloads(FcTC* t, const char* cls, const char* name, int argc, FcList* candidates) {
    int k, c, i;
    FC_DICT_EACH(t->classes, e) {
        FcClassDecl* sub = (FcClassDecl*)e->value;
        if (streq0((const char*)e->key, cls) || ClassDistance(t, (const char*)e->key, cls) <= 0) continue;
        for (k = 0; k < sub->members->count; k++) {
            FcMethodDecl* m;
            bool any = false;
            if (((FcStmt*)sub->members->items[k])->kind != SK_MethodDecl) continue;
            m = (FcMethodDecl*)sub->members->items[k];
            if (!streq0(m->name, name) || !Fits(m->params, argc)) continue;
            for (c = 0; c < candidates->count && !any; c++) {
                FcMethodDecl* cand = (FcMethodDecl*)candidates->items[c];
                bool same = cand->params->count == m->params->count;
                for (i = 0; same && i < m->params->count; i++)
                {
                    const char* ka = OverloadKey(t, (FcLambdaParam*)cand->params->items[i], cand);
                    const char* kb = OverloadKey(t, (FcLambdaParam*)m->params->items[i], m);
                    if (!streq0(ka, kb) && !strchr(ka, '$') && !strchr(kb, '$')) same = false;
                }
                if (same) any = true;
            }
            if (!any) return false;
        }
    }
    return true;
}
/* OverloadHintFor: the hint of a call whose overload the static types decide (candidates: FcCand*) */
static const char* OverloadHintFor(FcTC* t, FcMethodDecl* method, FcList* candidates, FcList* args, const char* receiverClass, bool virtualCall) {
    const char* declaringKey = NULL;
    FcClassDecl* declaring = NULL;
    FcList* methods;
    FcList* owners;
    FcList* assumptions;
    int i, ordinal = 0;
    if (fcDictHas(&t->interfaces, receiverClass)) return NULL;
    FC_DICT_EACH(t->classes, e) {
        FcClassDecl* cd = (FcClassDecl*)e->value;
        for (i = 0; i < cd->members->count && !declaring; i++) if (cd->members->items[i] == method) { declaring = cd; declaringKey = (const char*)e->key; }
        if (declaring) break;
    }
    if (!declaring) return NULL;
    methods = fcListNew(TC_);
    owners = fcListNew(TC_);
    for (i = 0; i < candidates->count; i++) { fcListAdd(TC_, methods, ((FcCand*)candidates->items[i])->method); fcListAdd(TC_, owners, declaring); }
    if (virtualCall && !DerivedKeepOverloads(t, receiverClass, method->name, args->count, methods)) return NULL;
    if (!(assumptions = Assumptions(t, methods, owners, args))) return NULL;
    for (i = 0; i < declaring->members->count; i++) {
        FcStmt* x = (FcStmt*)declaring->members->items[i];
        if (x == (FcStmt*)method) break;
        if (x->kind == SK_MethodDecl && streq0(((FcMethodDecl*)x)->name, method->name)) ordinal++;
    }
    return fcOverloadHintFormat(t, declaringKey, method->name, ordinal, method->params->count, args->count, assumptions);
}
/* ConstructorHint (asMethods: FcMethodDecl*) */
static const char* ConstructorHint(FcTC* t, FcClassDecl* decl, const char* className, FcConstructorDecl* chosen, FcList* asMethods, FcList* args) {
    FcList* owners = fcListNew(TC_);
    FcList* assumptions;
    int i, ordinal = 0;
    for (i = 0; i < asMethods->count; i++) fcListAdd(TC_, owners, decl);
    if (!(assumptions = Assumptions(t, asMethods, owners, args))) return NULL;
    for (i = 0; i < decl->members->count; i++) {
        FcStmt* k = (FcStmt*)decl->members->items[i];
        if (k == (FcStmt*)chosen) break;
        if (k->kind == SK_ConstructorDecl && ((FcConstructorDecl*)k)->params->count == chosen->params->count) ordinal++;
    }
    return fcOverloadHintFormat(t, className, "#new", ordinal, chosen->params->count, args->count, assumptions);
}
/* The unit of an inferred type argument that is not known here: the value has it when the call starts (SPEC 5.8, DECISIONS Nachtrag 25.12.2026 (5)) -
 * "$=int=1;2/ *" (without the space): the first of the values named that is not undefined says it - by the place of the argument from the last one (1), then what
 * is looked at of it: "/ *" the elements of an array, "/0:List" the type argument of the object as that class (docs/spec/BYTECODE.md). NULL as the
 * places: no value says it (undefined, the result of a lambda that has not run): a number without a unit - `int : any` is only what is written so. */
static const char* OpenUnitText(FcTC* t, const char* kind) {
    FcBuf b = {0};
    int i;
    t->unitOpen = true;
    if (t->unitPlaces == NULL || t->unitPlaces->count == 0) return kind;
    fcBufFmt(&b, "$=%s=", kind);
    for (i = 0; i < t->unitPlaces->count; i++) fcBufFmt(&b, "%s%s%s", i ? ";" : "", (const char*)t->unitPlaces->items[i], t->unitPath ? t->unitPath : "");
    return fcBufDone(TC_, &b);
}
/* TypeArgText(StaticType) / NumberTypeArgText (`!int`: `defined int`) */
static const char* NumberTypeArgText(FcTC* t, const char* kind, const FcST* type) {
    const char* demand;
    /* (with its width, as the compiler writes a type argument that is written out: "byte", "int[16]", "float[32]" - TypeArgText) */
    if (type->kind == STK_Int && type->raw) kind = "byte";
    else if (stArgWidth(TC_, type)) kind = TF(t, "%s[%d]", kind, type->bits);
    if (!type->unit) return type->anyUnit ? TF(t, "%s:any", kind) : OpenUnitText(t, kind);
    if (fcUIsUnitless(type->unit)) return kind;
    if (!(demand = DemandTextOf(t, type->unit))) return TF(t, "%s:any", kind);
    return TF(t, "%s:%s%s", kind, type->unitIsDimension ? "any " : "", demand);
}
/* an array or a lambda type, or a class with one as a type argument: its text is made from a TypeRef */
static bool TypeArgHasShape(const FcST* type) {
    int i;
    if (type == NULL) return false;
    if (type->kind == STK_Array || type->kind == STK_Lambda) return true;
    if (type->kind != STK_Class || type->args == NULL) return false;
    for (i = 0; i < type->args->count; i++) if (TypeArgHasShape((const FcST*)type->args->items[i])) return true;
    return false;
}
/* The TypeRef of an inferred type argument, as it is written out: `int[8][]`, `List<Dog[]>`, `int lambda<string>`. NULL: not known (an array of `any` or of a type
 * parameter). A unit that is not known here: unitOpen. */
static FcTypeRef* TypeArgRefOf(FcTC* t, const FcST* type, int depth) {
    FcTypeRef* r = NULL;
    int i;
    if (type == NULL || depth > 8) return NULL;
    switch (type->kind) {
        case STK_Int: case STK_Float: {
            const char* text = NumberTypeArgText(t, type->kind == STK_Int ? "int" : "float", type);
            const char* colon = strchr(text, ':');
            if (type->kind == STK_Int && type->raw) { r = fcTcTypeRef(t, "int", 8); r->isUnsigned = true; break; }
            r = fcTcTypeRef(t, type->kind == STK_Int ? "int" : "float", stArgWidth(TC_, type) ? stArgWidth(TC_, type) : FC_NULL_INT);
            if (colon) r->unit = colon + 1;
            break;
        }
        case STK_Bool: r = fcTcTypeRef(t, "bool", FC_NULL_INT); break;
        case STK_Char: r = fcTcTypeRef(t, "char", FC_NULL_INT); break;
        case STK_String: r = fcTcTypeRef(t, "string", FC_NULL_INT); break;
        case STK_Word: r = fcTcTypeRef(t, "word", FC_NULL_INT); break;
        case STK_Enum: r = type->cls ? fcTcTypeRef(t, type->cls, FC_NULL_INT) : NULL; break;
        case STK_Class:
            if (type->cls == NULL) return NULL;
            r = fcTcTypeRef(t, type->cls, FC_NULL_INT);
            if (type->args != NULL && type->args->count > 0) {
                r->typeArgs = fcListNew(TC_);
                r->typeArgCount = type->args->count;
                for (i = 0; i < type->args->count; i++) {
                    FcTypeRef* a = TypeArgRefOf(t, (const FcST*)type->args->items[i], depth + 1);
                    fcListAdd(TC_, r->typeArgs, a ? a : fcTcTypeRef(t, "any", FC_NULL_INT));
                }
            }
            break;
        case STK_Array: {
            const FcST* e = stElementArg(TC_, type);
            if (e == NULL || e->kind == STK_Lambda) return NULL;
            if (type->literal == 2 && e->kind != STK_Array) return NULL;
            if ((type->literal & 1) && stIsNumber(e) && (e->raw || e->bits)) { FcST* w = stCopy(TC_, e); if (w->raw) w->unit = FC_UNITLESS; w->raw = false; w->bits = 0; e = w; }
            if (type->argBits && type->argBits != ST_PlainBits && !e->bits) { FcST* w = stCopy(TC_, e); w->bits = type->argBits; e = w; }
            if (UnitOpen(e) && type->argBits) e = stWithUnit(TC_, e, FC_UNITLESS, false);   /* (written `int[]`, opened: stOpenArray) */
            r = TypeArgRefOf(t, e, depth + 1);
            if (r != NULL) {
                if (r->frozen && !type->frozen) r->plainRanks++;
                if (type->frozen) r->frozen = -1;
                r->arrayRank++; r->nonNull = type->da;
            }
            return r;
        }
        case STK_Lambda: {
            FcLambdaSignature* s;
            if (type->paramCount < 0 || type->selector) return NULL;
            s = (FcLambdaSignature*)fcAlloc(TC_, sizeof *s);
            s->paramTypeNames = fcListNew(TC_);
            s->paramTypes = fcListNew(TC_);
            for (i = 0; i < type->paramCount; i++) {
                FcTypeRef* p = type->params && i < type->params->count ? TypeArgRefOf(t, (const FcST*)type->params->items[i], depth + 1) : NULL;
                p = SigParamRef(t, p, i < 32 && ((type->refs >> i) & 1u));
                fcListAdd(TC_, s->paramTypes, p);
                fcListAdd(TC_, s->paramTypeNames, (void*)SigParamName(t, p));
            }
            if (type->ret) {
                const FcST* ret = stIsNumber(type->ret) && type->ret->unit == NULL && !type->ret->anyUnit ? stWithUnit(TC_, type->ret, FC_UNITLESS, false) : type->ret;   /* (UnitOfResult) */
                s->returnType = ret->kind == STK_Undefined ? fcTcTypeRef(t, "undefined", FC_NULL_INT) : TypeArgRefOf(t, ret, depth + 1);
                s->returnTypeName = s->returnType ? s->returnType->baseName : NULL;
            }
            r = fcTcTypeRef(t, "lambda", FC_NULL_INT);
            r->lambdaSignature = s;
            break;
        }
        default: return NULL;
    }
    if (r != NULL && type->da) r->nonNull = true;
    return r;
}
static const char* TypeArgTextOfType(FcTC* t, const FcST* type);
static const char* PlainTypeArgText(FcTC* t, const FcST* type);
static bool TypeArgHasLambda(const FcST* type) {
    int i;
    if (type == NULL) return false;
    if (type->kind == STK_Lambda) return true;
    if (type->kind == STK_Array) return TypeArgHasLambda(type->element);
    if (type->kind == STK_Class && type->args != NULL) for (i = 0; i < type->args->count; i++) if (TypeArgHasLambda((const FcST*)type->args->items[i])) return true;
    return false;
}
/* An array whose numbers have a unit that only the value knows (`ListOf([u!int])`), or a class with one as a type argument: "[$=int=1/ *" (without the space),
 * "List<[$=int=1/0:List/ *>" - "[" for each rank before the type of the elements, as for `T[]` (docs/spec/BYTECODE.md, feature level 12) */
static const char* OpenArrayText(FcTC* t, const FcST* type) {
    const FcST* e = stElementArg(TC_, type);
    const char* path = t->unitPath;
    const char* text;
    if ((type->literal & 1) && stIsNumber(e) && !e->raw && e->bits) { FcST* w = stCopy(TC_, e); w->bits = 0; e = w; }   /* (a literal's elements: TypeArgRefOf) */
    t->unitPath = TF(t, "%s/*", path ? path : "");
    text = TypeArgTextOfType(t, e);
    t->unitPath = path;
    if (!*text || text[0] == '\x01') return "";
    text = strchr(text, '$') ? TF(t, type->frozen ? "~[%s" : "[%s", text) : TF(t, type->frozen ? "%s~[]" : "%s[]", text);
    return type->da ? TF(t, "!%s", text) : text;
}
static const char* TypeArgTextOfType(FcTC* t, const FcST* type) {
    const char* text;
    if (TypeArgHasShape(type)) {
        FcList* places = t->unitPlaces;
        FcTypeRef* ref;
        bool open;
        t->unitPlaces = NULL; t->unitOpen = false;
        ref = TypeArgRefOf(t, type, 0);
        open = t->unitOpen;
        t->unitPlaces = places;
        if (ref == NULL || (open && TypeArgHasLambda(type))) return "";   /* (a lambda type says no unit: it stays open which one it is) */
        if (open && places != NULL && places->count > 0) return type->kind == STK_Array ? OpenArrayText(t, type) : PlainTypeArgText(t, type);
        /* (open, and no value says the unit: numbers without one, OpenUnitText) */
        if (t->rr->typeArgRefs == NULL) t->rr->typeArgRefs = fcListNew(TC_);
        fcListAdd(TC_, t->rr->typeArgRefs, ref);
        return TF(t, "\x01%d", t->rr->typeArgRefs->count - 1);
    }
    text = PlainTypeArgText(t, type);
    return type->da && *text ? TF(t, "!%s", text) : text;
}
static const char* PlainTypeArgText(FcTC* t, const FcST* type) {
    switch (type->kind) {
        case STK_Int: return NumberTypeArgText(t, "int", type);
        case STK_Float: return NumberTypeArgText(t, "float", type);
        case STK_Bool: return "bool";
        case STK_Char: return "char";
        case STK_String: return "string";
        case STK_Word: return "word";
        case STK_Enum: return type->cls ? type->cls : "";
        case STK_Class: {   /* (with its own type arguments, as the compiler writes them: `List<int>`; one that is not known `any`, none known the plain name) */
            FcBuf b = {0};
            bool any = false;
            int i;
            if (type->cls == NULL || type->args == NULL || type->args->count == 0) return type->cls ? type->cls : "";
            fcBufStr(&b, type->cls);
            for (i = 0; i < type->args->count; i++) {
                const FcST* a = (const FcST*)type->args->items[i];
                const char* path = t->unitPath;
                const char* text;
                if (t->unitPlaces != NULL) t->unitPath = TF(t, "%s/%d:%s", path ? path : "", i, type->cls);
                text = TypeArgTextOfType(t, a);
                t->unitPath = path;
                if (*text) any = true;
                fcBufFmt(&b, "%s%s", i ? "," : "<", *text ? text : "any");
            }
            fcBufChar(&b, '>');
            return any ? fcBufDone(TC_, &b) : type->cls;
        }
        case STK_Dynamic: return type->typeParam ? type->typeParam : "";
        default: return "";
    }
}

static bool IsFreshOrWorded(FcExpr* e) {
    if (e->kind == EK_UnaryExpr) { FcUnaryOp op = ((FcUnaryExpr*)e)->op; return op == UOP_DeepCopy || op == UOP_FlatCopy || op == UOP_Take || op == UOP_TryTake || op == UOP_Map; }
    return e->kind == EK_NewExpr || e->kind == EK_NewArrayExpr || e->kind == EK_NewBufferExpr || e->kind == EK_CallExpr || e->kind == EK_WithExpr
        || e->kind == EK_ArrayLiteralExpr || e->kind == EK_BinaryExpr || e->kind == EK_LambdaExpr;
}

/* a type that names one of the type parameters of `map` (in its type arguments, in the parameters of a lambda type) */
static bool TypeMentions(const FcTypeRef* type, FcDict* map, int depth) {
    int i;
    if (type == NULL || depth > 8) return false;
    if (type->baseName && fcDictHas(map, type->baseName)) return true;
    if (type->typeArgs) for (i = 0; i < type->typeArgs->count; i++) if (TypeMentions((const FcTypeRef*)type->typeArgs->items[i], map, depth + 1)) return true;
    if (type->lambdaSignature && type->lambdaSignature->paramTypes)
        for (i = 0; i < type->lambdaSignature->paramTypes->count; i++) if (TypeMentions((const FcTypeRef*)type->lambdaSignature->paramTypes->items[i], map, depth + 1)) return true;
    return false;
}
/* ---- `ref` is invariant (SPEC 5.4.2, DECISIONS Nachtrag 25.12.2026 (5)): the called code reads and writes the variable itself, so the variable has exactly the
 * type of the parameter - `any`, `defined` and the type arguments included. A variable of type `any` at a typed parameter is checked when the call starts. ---- */
static FcTcNarrow* NarrowOf(FcTC* t, const char* name);
static const FcST* FlowOf(FcTC* t, const char* name);
static bool IsRefVariable(const FcExpr* e) { return e != NULL && (e->kind == EK_IdentifierExpr || e->kind == EK_MemberExpr || e->kind == EK_IndexExpr); }
/* the type of the variable itself: not what a test in front of the call says of its value (`if (x is of int)`) */
static const FcST* RefVariableType(FcTC* t, const FcST* given, const FcExpr* ae) {
    const char* name = ae != NULL && ae->kind == EK_IdentifierExpr ? ((const FcIdentifierExpr*)ae)->name : NULL;
    FcTcNarrow* n = name != NULL ? NarrowOf(t, name) : NULL;
    int width = ae != NULL && ae->kind == EK_IndexExpr ? (int)FC_VALI(fcDictGet(&t->elementWidths, ae)) : 0;
    if (width != 0 && given != NULL && (given->kind == STK_Int || given->kind == STK_Float) && !given->raw && !given->bits) { FcST* r = stCopy(TC_, given); r->bits = width; return r; }
    return (n != NULL && !n->unbound) || (name != NULL && FlowOf(t, name) != NULL) ? Lookup(t, name) : given;   /* (nor the unit of the value in it now) */
}
/* declared `defined` (a `var` is as defined as what is assigned to it: its pin) */
static bool RefIsDefined(const FcST* x) { return x->nul == NUL_Defined && x->pin == NULL; }
static bool RefSaysDefined(const FcST* x) { return stIsValueKind(x) || HoldsUndefinedAsObject(x) || x->typeParam != NULL; }
/* the width of a number variable: 0 the program's */
static int RefWidth(FcTC* t, const FcST* x) { return ElementBitsOf(t, x, x->bits ? x->bits : x->wide); }
static const char* RefTypeText(FcTC* t, const FcST* x) {
    const FcTypeParam* own = x->typeParam != NULL ? WhereParamOf(t, x) : NULL;
    bool defined = x->kind == STK_Array ? ArrayDefinedState(x) == 1 : RefSaysDefined(x) && RefIsDefined(x);
    const char* text = own != NULL ? own->name : S_(t, x);
    if (own == NULL && (x->kind == STK_Int || x->kind == STK_Float) && (x->raw || RefWidth(t, x) != 0) && fcStartsWith(text, x->kind == STK_Int ? "int" : "float") && text[x->kind == STK_Int ? 3 : 5] != '[')
        text = TF(t, "%s%s", NumberText(t, x), text + (x->kind == STK_Int ? 3 : 5));
    return TF(t, "%s%s", defined ? "defined " : "", text);
}
static bool IsBareLambda(const FcST* x) { return x->kind == STK_Lambda && x->paramCount < 0 && x->params == NULL && x->ret == NULL; }
/* Does a variable of type `given` fit a `ref` parameter of type `declared` (NULL: it has none, it is `any`)? why: what could go wrong (NULL: said by the types) */
static bool RefFits(FcTC* t, const FcST* given, const FcST* declared, const FcExpr* ae, const char** why) {
    const char* inner = NULL;
    *why = NULL;
    if (given == NULL || given->silent || given->kind == STK_Undefined || (declared != NULL && declared->silent)) return true;
    if (stIsDynamic(given) && given->typeParam == NULL) return true;   /* (`any`: what it holds is checked when the call starts) */
    if (declared == NULL || (declared->declaredAny && declared->typeParam == NULL)) { *why = ", and may store any value in it"; return false; }
    if (given->typeParam != NULL || declared->typeParam != NULL) {
        const FcTypeParam* a = given->typeParam != NULL ? WhereParamOf(t, given) : NULL;
        const FcTypeParam* b = declared->typeParam != NULL ? WhereParamOf(t, declared) : NULL;
        if (t->bodySpecialized || (a == NULL && b == NULL) || (stIsDynamic(declared) && declared->typeParam == NULL) || (given->typeParam != NULL && declared->typeParam != NULL && (a == NULL || b == NULL))) return true;
        if (a == NULL || b == NULL || !streq0(a->name, b->name)) return false;
    } else if (stIsDynamic(declared)) return true;   /* (a type that is not known here) */
    else {
        if (given->kind != declared->kind) return false;
        switch (declared->kind) {
            case STK_Enum: if (!streq0(given->cls, declared->cls)) return false; break;
            case STK_Int: case STK_Float:   /* (owner, 26.12.2026: a variable of another width would hold a number it has no room for, or one it was not declared for) */
                if (given->raw != declared->raw || (!given->raw && RefWidth(t, given) != RefWidth(t, declared))) {
                    *why = given->raw || (!declared->raw && RefWidth(t, given) != 0 && (RefWidth(t, declared) == 0 || RefWidth(t, declared) > RefWidth(t, given))) ? ", and may store a number in it that does not fit" : ", and may read a number from it that does not fit";
                    return false;
                }
                break;
            case STK_Class:
                if (RelSameName(t, given->cls, declared->cls)) { if (!SameTypeArg(t, given, declared, 0, &inner)) { *why = inner ? TF(t, " (%s)", inner) : NULL; return false; } }
                else {
                    if (DerivesFrom(t, given->cls, declared->cls)) *why = TF(t, ", and may store an object in it that is no '%s'", S_(t, given));
                    return false;
                }
                break;
            case STK_Lambda:
                if (IsBareLambda(given) != IsBareLambda(declared) || !SameTypeArg(t, given, declared, 0, &inner)) { *why = inner ? TF(t, " (%s)", inner) : NULL; return false; }
                break;
            case STK_Array: {
                int have = ArrayDefinedState(given), want = ArrayDefinedState(declared);
                if (declared->element == NULL || given->element == NULL || RelOpen(given->element) != RelOpen(declared->element) || RelOpen(declared->element)) break;   /* (the checks of an array) */
                if (!ArrayElementFits(t, given->element, declared->element, 0, &inner)) { *why = inner ? TF(t, " (%s)", inner) : NULL; return false; }
                if (declared->element->kind == STK_Array || declared->element->raw || declared->element->kind == STK_Word) break;
                if (have == 1 && want != 1) { *why = ", and may store undefined in an element or an array that is not 'defined'"; return false; }
                if (want == 1 && have == 0) { *why = ", whose elements may be undefined"; return false; }
                break;
            }
            default: break;
        }
    }
    if (RefSaysDefined(declared) && !(ae != NULL && ae->kind == EK_IndexExpr && (given->raw || given->kind == STK_Word))   /* (an element of a buffer is always a number) */
        && !(ae != NULL && ae->kind == EK_IdentifierExpr && fcStartsWith(((const FcIdentifierExpr*)ae)->name, "__fire_arg"))) {   /* (`fire M(5)`: a copy that is nobody's variable) */
        if (RefIsDefined(given) && declared->nul != NUL_Defined) { *why = ", and may store undefined in it"; return false; }
        if (declared->nul == NUL_Defined && !RefIsDefined(given) && (given->pin == NULL || given->pin->flipped)) { *why = ", which may be undefined"; return false; }
    }
    return true;
}
static const char* ReceiverClass(FcTC* t, FcExpr* access);
static bool IsLocal(FcTC* t, const char* name);
static FcClassDecl* FrozenOf(FcTC* t, const FcST* target, const char* name, FcExpr* receiver);
static FcClassDecl* ReadonlyOwner(FcTC* t, const FcST* target, const char* name, FcExpr* receiver);
static const FcST* ThisClass(FcTC* t);
/* The class whose `readonly` field (frozen: false) or field of a frozen object (true) the variable `ae` is, where it must not be written; NULL: it may be written, or
 * nothing is known. `everywhere`: the receiver is not known, but every member of this name is a `readonly` field. */
static FcClassDecl* ReadonlyFieldOf(FcTC* t, FcExpr* ae, bool* frozen, bool* everywhere) {
    const FcResolvedRef* r = (const FcResolvedRef*)fcDictGet(t->refs, ae);
    const FcST* target;
    const char* name;
    FcExpr* receiver = NULL;
    FcClassDecl* d;
    *frozen = *everywhere = false;
    if (ae->kind == EK_IdentifierExpr) {
        if (r == NULL || r->kind != RR_ImplicitThisMember || t->cls == NULL) return NULL;
        name = ((FcIdentifierExpr*)ae)->name;
        target = ThisClass(t);
    } else if (ae->kind == EK_MemberExpr) {
        if (r != NULL && (r->kind == RR_StaticMember || r->kind == RR_EnumMember)) return NULL;
        name = ((FcMemberExpr*)ae)->name;
        receiver = ((FcMemberExpr*)ae)->target;
        target = receiver->kind == EK_ThisExpr && t->cls != NULL ? ThisClass(t) : (const FcST*)fcDictGet(&t->exprTypes, receiver);
    } else return NULL;
    if (target == NULL || target->kind != STK_Class) {
        *everywhere = target != NULL && stIsDynamic(target) && fcReadonlyEverywhere(t->classes, name);
        return NULL;
    }
    if ((d = FrozenOf(t, target, name, receiver)) != NULL) { *frozen = true; return d; }
    return ReadonlyOwner(t, target, name, receiver);
}
/* an element of a frozen array written, stepped, or given to a `ref` parameter */
static bool FrozenStore(FcTC* t, const FcST* array, int line) {
    if (array == NULL || array->kind != STK_Array || !array->frozen) return false;
    ReportError(t, TC_FrozenWriteCode, TF(t, "The elements of a '%s' never change: fill an array without 'frozen' and copy it ('copy!%s x'), or make a copy that can be written ('copy!%s xs')",
        S_(t, array), S_(t, array), S_(t, stThawed(TC_, array))), line);
    return true;
}
static void CheckRefArgument(FcTC* t, const FcST* given, const FcST* declared, FcExpr* ae, const char* parameter, const char* what, const char* who) {
    const char* why;
    bool wantsDefined = declared != NULL && (declared->nul == NUL_Defined || ArrayDefinedState(declared) == 1);
    if (ae->kind == EK_IndexExpr && FrozenStore(t, (const FcST*)fcDictGet(&t->exprTypes, ((FcIndexExpr*)ae)->target), ae->line)) return;
    if (IsRefVariable(ae)) {
        const char* owner = ae->kind == EK_IndexExpr ? NULL : ReceiverClass(t, ae);
        const char* name = ae->kind == EK_MemberExpr ? ((FcMemberExpr*)ae)->name : ae->kind == EK_IdentifierExpr ? ((FcIdentifierExpr*)ae)->name : NULL;
        if (owner != NULL && !(ae->kind == EK_IdentifierExpr && IsLocal(t, name)) && IsPropertyMember(t, stClassOf(TC_, owner, NULL), name)) {
            ReportError(t, TC_ArgumentCode, TF(t, "'%s' is a property, so it cannot be passed to %s: the %s reads and writes a variable itself - copy the value to a variable, and back after the call", name, parameter, who), ae->line);
            return;
        }
        {
            const FcResolvedRef* sr = (const FcResolvedRef*)fcDictGet(t->refs, ae);
            if (sr != NULL && sr->kind == RR_StaticMember && sr->storage == 2) {
                ReportError(t, TC_ReadonlyWriteCode, TF(t, "'%s.%s' is 'static readonly', so it cannot be passed to %s: the %s may write the variable - copy the value to a variable", PlainName(t, sr->className), name, parameter, who), ae->line);
                return;
            }
            if (sr != NULL && (sr->kind == RR_Local || sr->kind == RR_Global) && sr->storage == 2) {
                ReportError(t, TC_ReadonlyVariableCode, TF(t, "'%s' is 'readonly', so it cannot be passed to %s: the %s may write the variable - copy the value to a variable", name, parameter, who), ae->line);
                return;
            }
        }
        {
            bool frozen, everywhere;
            const FcClassDecl* d = ReadonlyFieldOf(t, ae, &frozen, &everywhere);
            if (d != NULL || everywhere) {
                const char* field = d != NULL ? TF(t, "%s.%s", PlainName(t, d->name), name) : name;
                ReportError(t, frozen ? TC_FrozenWriteCode : TC_ReadonlyWriteCode, TF(t, frozen ? "'%s' is a field of a frozen object, so it cannot be passed to %s: the %s may write it - copy the value to a variable"
                    : "'%s' is 'readonly', so it cannot be passed to %s: the %s may write it - copy the value to a variable", field, parameter, who), ae->line);
                return;
            }
        }
        given = RefVariableType(t, given, ae);
        if (!RefFits(t, given, declared, ae, &why)) {
            ReportError(t, TC_ArgumentCode, TF(t, "Cannot pass a variable of type '%s' to %s: it must have the type '%s' - the %s reads and writes the variable itself%s", RefTypeText(t, given), parameter,
                declared ? RefTypeText(t, declared) : "any", who, why ? why : ""), ae->line);
            return;
        }
        if (wantsDefined && given->kind != STK_Array && PinLive(given) != NULL) {   /* (a `var` that counts as defined so far) */
            PinSite(t, given->pin, true, true, TC_ArgumentCode, TF(t, "Cannot pass a variable of type '%s' to %s: it must have the type '%s' - the %s reads and writes the variable itself, which may be undefined",
                S_(t, given), parameter, RefTypeText(t, declared), who), ae->line);
            return;
        }
    }
    if (given->pin != NULL && !wantsDefined) PinFlip(t, given->pin);   /* (what is written through a `ref` is not seen here: a pinned `var` is typed "may be undefined") */
    if (declared == NULL || stIsDynamic(declared) || stIsDynamic(given) || given->kind == STK_Undefined) return;
    if (declared->kind != given->kind && declared->kind != STK_Class && declared->kind != STK_Object && declared->kind != STK_Lambda)
        ReportError(t, TC_ArgumentCode, TF(t, "Cannot pass a variable of type '%s' to %s: it must have the type '%s' - the %s reads and writes the variable itself", stStr(TC_, given), parameter, stStr(TC_, declared), who), ae->line);
    else CheckAssignable(t, stIsNumber(declared) && declared->unit == NULL && given->unit != NULL ? stWithUnit(TC_, given, NULL, false) : given, declared, ae->line, what, TC_ArgumentCode, ae);
}
/* `Swap<T>(ref T a, ref T b)`: T is the type of the variable - `defined` included -, whatever the values of other arguments are; of several variables one with a
 * declared type before a `var` and before an `any` */
static void BindRefArguments(FcTC* t, FcList* parameters, FcList* args, FcList* argExprs, FcDict* map, FcDict* open) {
    FcDict* rank = NULL;
    int i;
    for (i = 0; i < args->count && i < parameters->count; i++) {
        FcLambdaParam* p = (FcLambdaParam*)parameters->items[i];
        FcExpr* ae = (FcExpr*)argExprs->items[i];
        const FcST* given;
        FcST* own;
        int r;
        if (p == NULL || !p->byRef || p->type == NULL || p->type->typeArgs != NULL || p->type->arrayRank + p->arrayRanks->count > 0 || !fcDictHas(open, p->type->baseName) || !IsRefVariable(ae)) continue;
        given = RefVariableType(t, (const FcST*)args->items[i], ae);
        if (given->kind == STK_Undefined) continue;
        r = stIsDynamic(given) && given->typeParam == NULL ? 1 : given->pin != NULL ? 2 : 3;
        if (rank == NULL) rank = fcDictNew(TC_, FC_KEY_STR);
        if (FC_VALI(fcDictGet(rank, p->type->baseName)) >= r) continue;
        fcDictPut(rank, p->type->baseName, FC_IVAL(r));
        own = stCopy(TC_, given);
        if (p->type->nonNull || p->type->mayUndef) own->nul = NUL_Unknown;   /* (`ref defined T`, `ref undefined T`: the parameter says it) */
        else if (RefIsDefined(given)) own->da = true;
        else own->nul = NUL_Unknown;
        own->pin = NULL;
        fcDictPut(map, p->type->baseName, own);
    }
}
/* ---- `ref` and threads (SPEC 5.4.2, DECISIONS Nachtrag 25.12.2026 (6)): a call of an actor's method is a message that the actor's home runs later. The
 * method would write into the variable of the caller when it may be gone, and beside the caller's thread. Reported here, not checked at run time. ---- */
static bool IsActorClass(FcTC* t, const char* name) {
    int d;
    for (d = 0; d < 64 && name != NULL; d++) {
        FcClassDecl* decl = (FcClassDecl*)fcDictGet(t->classes, name);
        FcTypeRef* b;
        if (decl == NULL) return false;
        if (decl->isActor) return true;
        b = fcFirstClassBase(t, decl);
        name = b ? NameOf(t, b) : NULL;
    }
    return false;
}
/* (an expression may be typed more than once: one report) */
/* The types of the variables given to a call by `ref`, for the choice of an overload at run time (compiler2.c EmitRefType): only where a method (a
 * constructor: "#new") of that name has a `ref` parameter at all */
static const FcLambdaParam* FirstRefParam(const FcList* params);
static bool NoteRefArgs(FcTC* t, const char* name, const FcList* args) {   /* true: a variable of the call may go to a `ref` parameter */
    int i, k;
    bool any = false;
    if (t->refNames == NULL) {
        t->refNames = fcDictNew(TC_, FC_KEY_STR);
        FC_DICT_EACH(t->classes, e) {
            FcClassDecl* d = (FcClassDecl*)e->value;
            for (i = 0; i < d->members->count; i++) {
                FcStmt* m = (FcStmt*)d->members->items[i];
                FcList* ps = m->kind == SK_MethodDecl ? ((FcMethodDecl*)m)->params : m->kind == SK_ConstructorDecl ? ((FcConstructorDecl*)m)->params : NULL;
                if (FirstRefParam(ps) != NULL) fcSetAdd(t->refNames, m->kind == SK_MethodDecl ? ((FcMethodDecl*)m)->name : "#new");
            }
        }
    }
    if (args == NULL || args->count == 0) return false;
    if ((name == NULL || !fcDictHas(t->refNames, name)) && (args->count > 16 || TC_->lambdaRefs[args->count] == 0)) return false;   /* (a method, or a lambda in a variable of any name) */
    for (k = 0; k < args->count; k++) {
        FcExpr* a = (FcExpr*)args->items[k];
        const FcST* type;
        FcTypeRef* r;
        if (!IsRefVariable(a)) continue;
        any = true;
        {
            bool frozen, everywhere;
            if (ReadonlyFieldOf(t, a, &frozen, &everywhere) != NULL || everywhere) fcSetAdd(t->rr->refReadonly, a); else fcDictRemove(t->rr->refReadonly, a);
        }
        type = RefVariableType(t, (const FcST*)fcDictGet(&t->exprTypes, a), a);
        if (type == NULL || type->silent || type->typeParam != NULL || type->kind == STK_Dynamic || type->kind == STK_Undefined || type->kind == STK_Lambda) { fcDictRemove(t->rr->refArgTypes, a); continue; }
        r = type->kind == STK_Object ? fcTcTypeRef(t, "class", FC_NULL_INT) : ContextParamType(t, type);
        if (r != NULL) fcDictPut(t->rr->refArgTypes, a, r); else fcDictRemove(t->rr->refArgTypes, a);
    }
    return any;
}
static void ReportOnce(FcTC* t, const char* code, const char* message, int line, bool error) {
    int i;
    for (i = t->diagnostics->count - 1; i >= 0; i--) {
        const FcDiagnostic* d = (const FcDiagnostic*)t->diagnostics->items[i];
        if (d->line == line && d->origin == t->source + 1 && streq0(d->code, code) && streq0(d->message, message)) return;
    }
    if (error) ReportError(t, code, message, line); else Report(t, code, message, line);
}
static const FcLambdaParam* FirstRefParam(const FcList* parameters) {
    int i;
    for (i = 0; parameters != NULL && i < parameters->count; i++) if (((const FcLambdaParam*)parameters->items[i])->byRef) return (const FcLambdaParam*)parameters->items[i];
    return NULL;
}
static bool IsLocal(FcTC* t, const char* name);
/* a local variable or a parameter (`x`, `x.f`, `x[i]`): gone when the method that has it ends */
static const char* RefLocalOf(FcTC* t, const FcExpr* e) {
    while (e->kind == EK_MemberExpr || e->kind == EK_IndexExpr) e = e->kind == EK_MemberExpr ? ((const FcMemberExpr*)e)->target : ((const FcIndexExpr*)e)->target;
    return e->kind == EK_IdentifierExpr && IsLocal(t, ((const FcIdentifierExpr*)e)->name) ? ((const FcIdentifierExpr*)e)->name : NULL;
}
/* A call of `method` (parameters by argument: argParams) on `receiver` */
static void CheckRefAcross(FcTC* t, FcCallExpr* c, const FcMethodDecl* method, const FcST* receiver, FcList* argParams) {
    const FcExpr* target = c->callee->kind == EK_MemberExpr ? ((const FcMemberExpr*)c->callee)->target : NULL;
    const FcLambdaParam* p = NULL;
    FcExpr* arg = NULL;
    const char* local = NULL;
    bool self = target == NULL || target->kind == EK_ThisExpr, fired;
    int i;
    if (method == NULL || method->isStatic || argParams == NULL || (target != NULL && target->kind == EK_BaseExpr)) return;   /* (`base.M(x)`: an ordinary call) */
    for (i = 0; i < argParams->count && i < c->args->count; i++) {
        const FcLambdaParam* a = (const FcLambdaParam*)argParams->items[i];
        const char* name;
        if (a == NULL || !a->byRef || !IsRefVariable((FcExpr*)c->args->items[i])) continue;
        name = RefLocalOf(t, (FcExpr*)c->args->items[i]);
        if (p == NULL || (local == NULL && name != NULL)) { p = a; arg = (FcExpr*)c->args->items[i]; local = name; }
    }
    if (p == NULL) return;
    fired = target != NULL && target->kind == EK_IdentifierExpr && streq0(((const FcIdentifierExpr*)target)->name, "__fire_this__");
    if (receiver == NULL || receiver->kind != STK_Class || !IsActorClass(t, receiver->cls)) {
        if (fired) ReportOnce(t, TC_RefAwayCode, TF(t, "'fire %s(...)' gives the thread copies of its arguments, but '%s' of '%s' is a 'ref' parameter: what the thread writes does not reach the variable here - wait for the call "
            "('await %s(...)'), or let the thread send the result", method->name, p->name, method->name, method->name), arg->line, false);
        return;
    }
    if (c->awaited) {
        if (t->inUntil > 0) ReportOnce(t, TC_RefAwayCode, TF(t, "The actor writes into the variable given to the 'ref' parameter '%s' of '%s', but the 'await' may end by its 'until' before the method does: it would write into a variable that "
            "may be gone, beside this thread - let the method return the value", p->name, method->name), arg->line, false);
        return;
    }
    if (self) {
        if (local != NULL) ReportOnce(t, TC_RefAwayCode, TF(t, "'%s(...)' is a message to the actor itself: it runs later, when the local variable '%s' given to the 'ref' parameter '%s' may be gone - write 'await this.%s(...)', which runs it at once",
            method->name, local, p->name, method->name), arg->line, false);
        return;
    }
    ReportOnce(t, TC_RefToActorCode, TF(t, "'%s(...)' is a message to the actor '%s': its thread runs it later and would write into the variable given to the 'ref' parameter '%s', which may be gone by then - write 'await' in front of the call "
        "(the variable lives until the method is done), or let the method return the value", method->name, S_(t, receiver), p->name), arg->line, true);
}
/* The declaration in an actor: the caller of a public method may be another thread (a private or protected one is called by the actor alone) */
static void CheckRefInActor(FcTC* t, const FcMethodDecl* m) {
    const FcLambdaParam* p = FirstRefParam(m->params);
    if (p == NULL || m->isStatic || m->access != ACC_Public || t->cls == NULL || !IsActorClass(t, t->cls->name)) return;
    Report(t, TC_RefAwayCode, TF(t, "'%s' of the actor '%s' has the 'ref' parameter '%s': a call is a message that the actor's thread runs later - it would write into a variable of the caller that may be gone, beside the caller's thread. "
        "Every caller must write 'await' (its variable lives until the method is done); a result is safer", m->name, PlainName(t, t->cls->name), p->name), m->h.line);
}
/* CheckArguments: parameters may hold NULL (an argument without a parameter) */
static void CheckArguments(FcTC* t, FcList* parameters, FcList* args, FcList* argExprs, const char* callee, FcDict* map) {
    int i;
    for (i = 0; i < args->count && i < parameters->count; i++) {
        FcLambdaParam* parameter = (FcLambdaParam*)parameters->items[i];
        const FcST* declared;
        const FcST* got;
        FcExpr* ae = (FcExpr*)argExprs->items[i];
        if (parameter && parameter->byRef) {   /* (what is written through a `ref` is not seen here: a pinned `var` is typed "may be undefined") */
            declared = Declared(t, parameter->type, parameter->arrayRanks->count, map);
            CheckRefArgument(t, (const FcST*)args->items[i], declared, ae, TF(t, "the 'ref' parameter '%s' of '%s'", parameter->name, callee), TF(t, "parameter '%s' of '%s'", parameter->name, callee), "method");
        }
        if (!parameter || parameter->byRef) continue;
        if (parameter->type && parameter->type->lambdaSignature && parameter->type->lambdaSignature->isExpression) continue;
        declared = Declared(t, parameter->type, parameter->arrayRanks->count, map);
        AnyUnitTaken(t, ae, TakesAnyUnit(declared));
        if (declared) {
            FcLambdaParam* outer = t->argParam;
            t->argParam = parameter;
            CheckAssignable(t, (const FcST*)args->items[i], declared, ae->line, TF(t, "parameter '%s' of '%s'", parameter->name, callee), TC_ArgumentCode, ae);
            t->argParam = outer;
        }
        /* (a parameter typed by a type parameter - `T item` with T a lambda type, `lambda<T> f` of a generic method: the call checks the lambda against the
         * type it has here, the method could not know it - DECISIONS Nachtrag 21.12.2026 (6), points 3 and 6) */
        if (declared && map && parameter->arrayRanks->count == 0 && TypeMentions(parameter->type, map, 0)) NoteLambdaStoreAs(t, ae, (const FcST*)args->items[i], declared, true);
        got = (const FcST*)args->items[i];
        if (declared && declared->kind == STK_Array && declared->element->raw && (declared->element->kind == STK_Int || declared->element->kind == STK_Word)
            && got->kind == STK_Array && got->element && !(got->element->raw && got->element->kind == declared->element->kind) && !IsFreshOrWorded(ae)) {
            const char* w = declared->element->kind == STK_Word ? "word" : "byte";
            Report(t, TC_ArrayToBufferCode, TF(t, "The parameter '%s' of '%s' is a %s buffer, the argument an array: the method gets a new buffer with its elements, and what it writes does not reach the array. Pass a buffer (`%s data[] = ...`, `new %s[n]`)",
                parameter->name, callee, w, w, w), ae->line);
        }
    }
}

static FcList* ArgParams(FcTC* t, FcList* parameters, FcList* names, int argCount, const char* callee, int line) {
    FcList* result = fcListNew(TC_);
    int i, k;
    for (i = 0; i < argCount; i++) {
        const char* name = names && i < names->count ? (const char*)names->items[i] : NULL;
        FcLambdaParam* param = NULL;
        if (name == NULL) { fcListAdd(TC_, result, i < parameters->count ? parameters->items[i] : NULL); continue; }
        for (k = 0; k < parameters->count && !param; k++) if (streq0(((FcLambdaParam*)parameters->items[k])->name, name)) param = (FcLambdaParam*)parameters->items[k];
        if (param == NULL) ReportError(t, TC_NamedArgumentCode, TF(t, "'%s' has no parameter '%s'", callee, name), line);
        fcListAdd(TC_, result, param);
    }
    if (names)
        for (k = 0; k < parameters->count; k++) {
            FcLambdaParam* p = (FcLambdaParam*)parameters->items[k];
            if (!fcListHasPtr(result, p) && p->defaultValue == NULL)
                ReportError(t, TC_NamedArgumentCode, TF(t, "The parameter '%s' of '%s' gets no value (it has no default value)", p->name, callee), line);
        }
    return result;
}

#include "typechecker2.c"
