/* native/forge/ast.h - the syntax tree: expressions, statements and types as tagged structs from the arena. The dump (ast.c) prints the fields of a
 * struct in their order here. An absent value: NULL for pointers and lists, FC_NULL_INT for an int that need not be there. */
#ifndef FORGE_AST_H
#define FORGE_AST_H

#define FC_NULL_INT INT32_MIN

typedef struct FcExpr FcExpr;
typedef struct FcStmt FcStmt;
typedef struct FcBlockStmt FcBlockStmt;

/* ---- enums of the tree (the dump prints the names without their prefix) ---- */
typedef enum FcUnaryOp { UOP_Negate, UOP_LogicalNot, UOP_BitNot, UOP_Dereference, UOP_AddressOf, UOP_FlatCopy, UOP_DeepCopy, UOP_Take, UOP_Trust, UOP_TryTake, UOP_TryDelete, UOP_Map, UOP__NONE } FcUnaryOp;
typedef enum FcBinaryOp { BOP_Add, BOP_Sub, BOP_Mul, BOP_Div, BOP_Mod, BOP_Eq, BOP_NotEq, BOP_Lt, BOP_LtEq, BOP_Gt, BOP_GtEq, BOP_And, BOP_Or, BOP_BitAnd, BOP_BitOr,
    BOP_BitXor, BOP_ShiftLeft, BOP_ShiftRight, BOP_Power, BOP_ShiftRightLogical, BOP_Coalesce, BOP__NONE } FcBinaryOp;
/* the access of a member (SPEC 5.1 "Access"): a field, a property or a method without a modifier is private, a constructor without one public;
 * accessExplicit on the declarations says whether the modifier was written (an override must write it) */
typedef enum FcAccess { ACC_Public, ACC_Private, ACC_Protected } FcAccess;
typedef enum FcCoerceDirection { COE_Factor, COE_From, COE_To } FcCoerceDirection;
typedef enum FcConstraintKind { TCK_IsOf, TCK_IsIn } FcConstraintKind;
typedef enum FcGlobalJobsMode { GJM_Sync, GJM_Safepoints, GJM_Sleep } FcGlobalJobsMode;
/* StackTraceMode (docs/spec/STACKTRACE.md): the byte of the program file */
typedef enum FcStackTraceMode { STM_Off, STM_Calls, STM_Lines } FcStackTraceMode;

/* ---- values (a LiteralExpr's Value) ---- */
typedef enum FcValueKind { VK_Bool, VK_Int, VK_Float, VK_Char, VK_String, VK_Undefined } FcValueKind;
typedef struct FcValue { FcValueKind kind; int64_t i; double f; bool b; bool decimal; const char* s; const char* unit; const struct FcU* unitv; } FcValue;   /* unit: its text, NULL: unitless; unitv: Unit.Parse of the suffix (the type checker); decimal: a whole number written with decimal digits - from 2^63 on it is no bit pattern, as `0x...` and `0b...` are (TC070) */

/* ---- TypeRef, LambdaSignature ---- */
/* paramTypes: the TypeRef of each parameter type as written (`lambda<int[], List<int>, lambda<int>>`; NULL: only the names - a selector, a program
 * file); namespaces: where the signature stands, so that its names resolve as every other type there (CurrentNamespaces) */
typedef struct FcLambdaSignature { const char* returnTypeName; FcList* paramTypeNames; bool isSelector; const char* selectorKind; bool isExpression;
    FcList* paramTypes; FcList* namespaces; bool returnAnyArgs; /* (`generic List lambda<int>`: the result is a List of any type arguments) */
    struct FcTypeRef* returnType; /* the result as a whole type where its name does not say it: `List<int> lambda<int>`, `int[] lambda<string>`, a lambda type (NULL: returnTypeName) */ } FcLambdaSignature;
typedef struct FcTypeRef {
    const char* baseName; int bitWidth; int pointerDepth; FcLambdaSignature* lambdaSignature; FcList* namespaces; const char* unit;
    int arrayRank; int typeArgCount; FcList* typeArgs; bool isUnsigned; bool nonNull;
    bool ofParam; int paramRank;  /* stands for a type parameter (`T`, `T[]`: with that many ranks) in a class that got the code from `class extends IFoo<T>` (fcTpRenameRef) */
    bool mayUndef;  /* `undefined T x`: a value that may be undefined, said explicitly - for a type parameter it takes the `defined` of the type argument away (SPEC 8.10b) */
    bool anyArgs;   /* `generic List`: an object of the generic class with whatever type arguments (DECISIONS Nachtrag 21.12.2026 (7)) - no typeArgs */
    int frozen;     /* `frozen int xs[]`: the array never changes (docs/spec/FROZEN_ARRAYS.md) - the line of the word, 0: an ordinary array */
    int plainRanks; /* ... an array of frozen arrays, `T[]` with a `T` = `frozen int[]`: that many outer ranks are ordinary ones (no written type has any) */
    bool byRef;     /* a parameter type of a lambda type written with `ref` (`lambda<ref int>`); its name in paramTypeNames says it too: "ref int" */
} FcTypeRef;

typedef struct FcLambdaParam { const char* name; FcTypeRef* type; FcList* arrayRanks; FcExpr* defaultValue; bool byRef; } FcLambdaParam;

/* ---- expressions ---- */
#define FC_EXPR_KINDS(X) \
    X(LiteralExpr) X(TypeBitsExpr) X(IdentifierExpr) X(ThisExpr) X(BaseExpr) X(SelfClassExpr) X(LambdaExpr) X(SyncExpr) X(SyncGlobalsExpr) \
    X(ProbeExpr) X(TryProcessExpr) X(TryCallExpr) X(ConditionalAccessExpr) X(ConditionalTargetExpr) X(NewExpr) X(NewArrayExpr) X(NewBufferExpr) \
    X(ArrayLiteralExpr) X(InterpolatedStringExpr) X(ThrowExpr) X(UnaryExpr) X(BinaryExpr) X(RebindExpr) X(ConditionalExpr) X(UnitCoerceExpr) \
    X(TypeCoerceExpr) X(IsInExpr) X(RangeExpr) X(IsOfExpr) X(IsFromExpr) X(UntilExpr) X(AwaitOnExpr) X(CallExpr) X(MemberExpr) X(IndexExpr) \
    X(AssignExpr) X(WithExpr) X(IncDecExpr) X(CatchExpr)
typedef enum FcExprKind {
#define FC_EK(n) EK_##n,
    FC_EXPR_KINDS(FC_EK)
#undef FC_EK
    EK__COUNT
} FcExprKind;

struct FcExpr { FcExprKind kind; int line; };

typedef struct FcCapture { const char* name; bool handover; bool direct, own; /* written in this body itself, not in a lambda or thread inside; at a variable the body declares itself (an error) */ } FcCapture;   /* an entry of LambdaExpr.CaptureModes */

typedef struct { FcExpr h; FcValue value; } FcLiteralExpr;
typedef struct { FcExpr h; const char* baseName; int width; } FcTypeBitsExpr;
typedef struct { FcExpr h; const char* name; int captureWord; /* what stands before it: 0 nothing, 1 `taking`, 2 `handover` */ } FcIdentifierExpr;
typedef struct { FcExpr h; } FcThisExpr, FcBaseExpr, FcSelfClassExpr, FcSyncGlobalsExpr, FcConditionalTargetExpr;
typedef struct { FcExpr h; FcList* params; FcExpr* onTarget; FcBlockStmt* body; bool autoCapture; FcList* captureModes; bool expressionBody; bool lendCaptures; } FcLambdaExpr;
typedef struct { FcExpr h; bool isTry; bool isFlat; FcExpr* target; } FcSyncExpr;
typedef struct { FcExpr h; FcExpr* target; const char* member; bool isChanging; FcExpr* handler; } FcProbeExpr;
typedef struct { FcExpr h; FcExpr* target; } FcTryProcessExpr;
typedef struct { FcExpr h; FcExpr* call; } FcTryCallExpr;
typedef struct { FcExpr h; FcTypeRef* typeRef; FcExpr* operand; } FcCatchExpr;   /* `catch expr`, `catch Type expr` (typeRef NULL: every exception), SPEC 7.7 */
typedef struct { FcExpr h; FcExpr* target; FcExpr* inner; FcExpr* placeholder; bool checkMember; const char* member; } FcConditionalAccessExpr;
typedef struct { FcExpr h; FcTypeRef* classRef; FcList* args; FcList* typeArgs; FcList* argNames; } FcNewExpr;
typedef struct { FcExpr h; FcTypeRef* elementType; FcList* sizeExprs; } FcNewArrayExpr;
typedef struct { FcExpr h; FcExpr* sizeExpr; bool words; } FcNewBufferExpr;
typedef struct { FcExpr h; FcList* elements; } FcArrayLiteralExpr;
typedef struct FcInterpolationPart { bool isExpression; const char* text; FcExpr* expression; const char* format; } FcInterpolationPart;
typedef struct { FcExpr h; FcList* parts; } FcInterpolatedStringExpr;
typedef struct { FcExpr h; FcExpr* value; } FcThrowExpr;
/* typedCopy: `copy!T x`, `flat!T x`, `copy! x` (docs/spec/TYPING.md 4.9) - copyType the T written (NULL: `copy! x`, the type checker takes it from the target and
 * puts it here); copyCut: `copy$T x` (the elements are cut like `x$T`, not checked like `x!T`) */
/* UOP_Map: `map!T x`, `map! x` (mapping.c) - a typedCopy too; mapKey: where it stands in the program (source:line:column) */
typedef struct { FcExpr h; FcUnaryOp op; FcExpr* operand; bool typedCopy; bool copyCut; FcTypeRef* copyType; const char* mapKey; } FcUnaryExpr;
/* checked: the operation of `x += y`, `-=`, `*=`, `/=`, `^=` - a whole number that does not fit throws (SPEC 1.1; not in `x$ += y`, which cuts) */
/* caseTest: the `==` (or `!=`) of a case of a switch with its value - a case of another kind never matches (it is no undefined, OP_EqCase) */
typedef struct { FcExpr h; FcBinaryOp op; FcExpr* left; FcExpr* right; bool floatPower; bool caseTest; bool checked; } FcBinaryExpr;
typedef struct { FcExpr h; FcExpr* lambda; FcExpr* target; } FcRebindExpr;
typedef struct { FcExpr h; FcExpr* condition; FcExpr* then; FcExpr* otherwise; } FcConditionalExpr;
typedef struct { FcExpr h; FcExpr* operand; const char* targetUnitName; bool relabel; } FcUnitCoerceExpr;
typedef struct { FcExpr h; FcExpr* operand; int targetTypeKeyword; int width; bool isUnsigned; FcTypeRef* targetClass; bool cut; } FcTypeCoerceExpr;   /* keyword: a FcTokenType, -1 null; cut: `x$T` (TYPING 4.2.1) */
typedef struct { FcExpr h; FcExpr* operand; const char* unitName; } FcIsInExpr;
typedef struct { FcExpr h; FcExpr* from; FcExpr* to; } FcRangeExpr;
/* bindName: the pattern `x is of T y` (SPEC 6) - the variable it binds where the test succeeded; the parser declares it before the statement and
 * assigns it in the condition (`x is of T && ((y = x!T) is alive)`), the type checker knows where it is bound */
typedef struct { FcExpr h; FcExpr* operand; FcTypeRef* typeRef; const char* bindName;
    FcTypeRef* stands; /* `T is of X` in a method of `class extends IFoo<T>`: what the class gives for T (NULL: the operand is what it is) */ } FcIsOfExpr;
typedef struct { FcExpr h; FcExpr* operand; FcExpr* ownerExpr; bool transitive; const char* place; bool bare; } FcIsFromExpr;   /* bare: `x is local`, `x is global`, `x is temporary` (no `from`) */
typedef struct { FcExpr h; FcExpr* inner; FcList* limits; } FcUntilExpr;
typedef struct { FcExpr h; FcExpr* lambda; FcList* args; } FcAwaitOnExpr;
typedef struct { FcExpr h; FcExpr* callee; FcList* args; FcList* typeArgs; FcList* argNames; bool awaited; bool dedicated; } FcCallExpr;
typedef struct { FcExpr h; FcExpr* target; const char* name; } FcMemberExpr;
typedef struct { FcExpr h; FcExpr* target; FcExpr* index; } FcIndexExpr;
typedef struct { FcExpr h; FcExpr* target; FcExpr* value; bool replace; bool parenthesized; bool pattern; char cast; } FcAssignExpr;   /* parenthesized: an assignment in parentheses (`if ((a = b))`); pattern: the binding of a pattern (`x is of T y`); cast: '!' or '$' of `x! = y`, `x$ += y` - the value is the cast `y!`, `(x + y)$` to the type of x */
static inline bool fcIsComparison(FcBinaryOp op) { return op == BOP_Eq || op == BOP_NotEq || op == BOP_Lt || op == BOP_LtEq || op == BOP_Gt || op == BOP_GtEq; }
/* the operation of a compound assignment - `x += y` is `x = x + y` with the same node as the target, `x$ += y` the cast of it (the parser); NULL: a plain `=` */
static inline FcBinaryExpr* fcCompoundOf(const FcAssignExpr* a) {
    FcExpr* v = a->cast && a->value->kind == EK_TypeCoerceExpr ? ((FcTypeCoerceExpr*)a->value)->operand : a->value;
    return v->kind == EK_BinaryExpr && ((FcBinaryExpr*)v)->left == a->target ? (FcBinaryExpr*)v : NULL;
}
typedef struct FcWithSet { int line; const char* name; FcExpr* value; } FcWithSet;
typedef struct { FcExpr h; FcExpr* source; FcUnaryOp copy; FcList* sets; } FcWithExpr;   /* copy: UOP__NONE for null; UOP_Map: the new object of a `map!T x` (nothing is copied) */
/* `map!T x`: what the first run of the front end found for the second (mapping.c) - by FcUnaryExpr.mapKey: the method to call and the names of its `with { ... }`
 * that are arguments of it (they go to the constructor), or that it is a plain `copy x`; the generated class of a source with a line of the program for each of its own */
typedef struct FcMapSite { bool copies, defined; const char* className; const char* method; FcList* toConstructor; struct FcMapClass* cls; struct FcMapPair* pair; } FcMapSite;
typedef struct FcMapSource { int source; const char* text; FcList* lines; } FcMapSource;
typedef struct FcMaps { bool again; struct FcDict* sites; FcList* classes; FcList* sources; FcList* processed; FcList* modules; int processedCount, moduleCount, diagCount, declaredCount; } FcMaps;
typedef struct { FcExpr h; FcExpr* target; bool isIncrement; bool isPrefix; bool cut; int cutTo; } FcIncDecExpr;   /* cut: `x$++`; cutTo: the width it cuts to (the type checker; fire_stepCut: 1 byte, 2..4 int[8], int[16], int[32], 5 word, 6 char) */

/* ---- statements ---- */
#define FC_STMT_KINDS(X) \
    X(BlockStmt) X(ExprStmt) X(NoOpStmt) X(NoShadowDirective) X(GlobalJobsDirective) X(StackTraceDirective) X(TypeCheckDirective) X(TimeoutDirective) X(EndWaitDirective) \
    X(EnumDecl) X(VarDeclStmt) X(IfStmt) X(WhileStmt) X(DoWhileStmt) X(UnitDeclStmt) X(ForStmt) X(ForeachStmt) X(ReturnStmt) X(ThrowStmt) \
    X(DeleteStmt) X(BreakStmt) X(ContinueStmt) X(FireStmt) X(SectionEnterStmt) X(SectionExitStmt) X(SilenceStmt) X(PostGlobalStmt) X(ProcessStmt) \
    X(LeaveStmt) X(TerminateStmt) X(CatchThreadsDecl) X(CatchTerminateDecl) X(TryStmt) X(FieldDecl) X(MethodDecl) X(ConstructorDecl) \
    X(DestructorDecl) X(ClassDecl) X(InterfaceDecl) X(ExternDecl) X(UnsafeStmt) X(PropertyDecl) X(ClassExtensionDecl) X(NamespaceDecl)
typedef enum FcStmtKind {
#define FC_SK(n) SK_##n,
    FC_STMT_KINDS(FC_SK)
#undef FC_SK
    SK__COUNT
} FcStmtKind;

struct FcStmt { FcStmtKind kind; int source; int line; };

struct FcBlockStmt { FcStmt h; FcList* statements; };
typedef struct { FcStmt h; FcExpr* expression; } FcExprStmt;
typedef struct { FcStmt h; } FcNoOpStmt, FcNoShadowDirective, FcSectionEnterStmt, FcSectionExitStmt, FcLeaveStmt;
typedef struct { FcStmt h; FcGlobalJobsMode mode; } FcGlobalJobsDirective;
typedef struct { FcStmt h; FcStackTraceMode mode; } FcStackTraceDirective;
typedef struct { FcStmt h; bool strict; } FcTypeCheckDirective;
typedef struct { FcStmt h; FcExpr* value; } FcTimeoutDirective, FcEndWaitDirective;
typedef struct FcEnumMember { const char* name; FcExpr* valueExpr; } FcEnumMember;
typedef struct { FcStmt h; const char* name; FcList* members; bool isFlags; } FcEnumDecl;
typedef struct { FcStmt h; const char* name; FcTypeRef* type; FcList* arrayRanks; FcExpr* initializer; bool isReadonly; FcList* switchValues; bool isPattern; bool isGenerated; } FcVarDeclStmt;   /* switchValues: the variable holds the subject of a `switch` - the values of its cases; isPattern: the variable of a pattern `x is of T y` (bound only where the test succeeded); isGenerated: a variable the parser made (`__switchN__`, `__withN__`) - no diagnostics about its type */
typedef struct { FcStmt h; FcExpr* condition; FcStmt* then; FcStmt* otherwise; FcStmt* undefinedBranch; } FcIfStmt;   /* undefinedBranch: `if (c) {} undefined {}` - runs when c is undefined (without one: otherwise) */
typedef struct { FcStmt h; FcExpr* condition; FcStmt* body; } FcWhileStmt;
typedef struct { FcStmt h; FcStmt* body; FcExpr* condition; } FcDoWhileStmt;
typedef struct FcUnitCoerce { int line; FcCoerceDirection direction; const char* targetUnit; FcExpr* conversion; } FcUnitCoerce;
typedef struct { FcStmt h; const char* name; const char* symbol; bool prefixed; FcList* coerces; } FcUnitDeclStmt;
typedef struct { FcStmt h; FcStmt* init; FcExpr* condition; FcExpr* increment; FcStmt* body; } FcForStmt;
typedef struct { FcStmt h; const char* varName; FcExpr* iterable; FcStmt* body; } FcForeachStmt;
typedef struct { FcStmt h; FcExpr* value; } FcReturnStmt, FcThrowStmt, FcTerminateStmt;
typedef struct { FcStmt h; FcExpr* target; } FcDeleteStmt, FcProcessStmt;
typedef struct { FcStmt h; int levels; } FcBreakStmt, FcContinueStmt;
typedef struct FcFireTakingCapture { const char* varName; FcExpr* source; bool handover; bool isImplicit; } FcFireTakingCapture;
typedef struct FcFireWith { const char* varName; FcExpr* source; } FcFireWith;
typedef struct { FcStmt h; FcList* takingCaptures; FcList* with; FcBlockStmt* body; bool dedicated; FcList* until; } FcFireStmt;
typedef struct { FcStmt h; FcExpr* target; const char* member; bool memberForm; } FcSilenceStmt;
typedef struct { FcStmt h; FcExpr* lambda; FcList* args; bool onTarget; int withCount; } FcPostGlobalStmt;
typedef struct { FcStmt h; FcTypeRef* typeRef; const char* varName; FcBlockStmt* body; } FcCatchThreadsDecl;
typedef struct { FcStmt h; const char* varName; FcBlockStmt* body; } FcCatchTerminateDecl;
typedef struct FcCatchClause { int source; int line; FcTypeRef* typeRef; const char* varName; FcBlockStmt* body; } FcCatchClause;
typedef struct { FcStmt h; FcBlockStmt* tryBlock; FcList* catches; FcBlockStmt* finallyBlock; bool isSyncSection; } FcTryStmt;
typedef struct FcAttributeDecl { int line; int column; const char* name; FcList* args; FcList* argTexts; } FcAttributeDecl;
typedef struct { FcStmt h; FcTypeRef* type; FcList* arrayRanks; const char* name; FcExpr* initializer; bool isReadonly; FcAccess access; bool isStatic; FcList* attributes; bool accessExplicit;
    bool paramFirst; /* a `T v` of a type parameter that starts unset: with a `defined` type argument it has a first value (OpCode.FirstValue) */ } FcFieldDecl;
/* name: the unit of `is in "m"`, the outer name of the type of `is of T` (`List` of `is of List<int>`; what the run time checks); type: that type as written;
 * namespaces: where it stands (`is of IB`) */
typedef struct FcTypeConstraint { FcConstraintKind kind; const char* name; FcList* namespaces; FcTypeRef* type; } FcTypeConstraint;
typedef struct FcTypeConstraintGroup { FcList* constraints; } FcTypeConstraintGroup;
/* variance: the declared variance of a type parameter of an interface (TYPING 3.2): 0 none, 1 `out T`, 2 `in T` */
/* stands: what the name stands for in a class that got the method from `class extends IFoo<T>` and implements `IFoo<int>` (FcMethodDecl.receiverWhere; NULL: a
 * type parameter of the class) */
typedef struct FcTypeParam { const char* name; FcList* constraintGroups; int variance; struct FcTypeRef* stands; } FcTypeParam;
typedef struct { FcStmt h; FcTypeRef* returnType; const char* name; FcList* params; FcBlockStmt* body; FcList* typeParams; FcAccess access; bool isStatic;
    FcList* attributes; bool isOverride; FcList* specialization; bool accessExplicit;
    bool ofInterface;   /* a method of `class extends IFoo<T>` as the classes that implement IFoo have it: checked once, in the class `$IFoo` (FcClassDecl.ofInterface) */
    FcList* receiverWhere; } FcMethodDecl;   /* receiverWhere: FcTypeParam* - what the method asks of the type parameters of its class, of `class extends T[]`, `class extends List<T>` (NULL: nothing) - checked where it is called */
typedef struct { FcStmt h; FcList* params; FcList* baseArgs; FcBlockStmt* body; FcAccess access; bool accessExplicit; FcList* attributes; } FcConstructorDecl;
typedef struct { FcStmt h; FcBlockStmt* body; } FcDestructorDecl, FcUnsafeStmt;
typedef struct { FcStmt h; const char* name; FcList* baseRefs; FcList* members; FcList* typeParams; bool isActor; FcList* attributes; bool isFrozen;
    bool ofInterface;   /* `$IFoo`: the methods of `class extends IFoo<T>` as they are written - for the checks and for a value of the type IFoo; no class at run time */ } FcClassDecl;
typedef struct FcInterfaceMethodSig { int line; FcTypeRef* returnType; const char* name; FcList* params; } FcInterfaceMethodSig;
typedef struct FcInterfacePropertySig { int line; FcTypeRef* type; const char* name; bool hasGet; bool hasSet; } FcInterfacePropertySig;
typedef struct { FcStmt h; const char* name; FcList* methods; FcList* typeParams; FcList* baseRefs; FcList* properties; } FcInterfaceDecl;
typedef struct { FcStmt h; FcTypeRef* returnType; const char* name; FcList* params; const char* libName; const char* inlineC; int inlineLine; const char* displayName; } FcExternDecl;
typedef struct { FcStmt h; FcTypeRef* type; const char* name; FcBlockStmt* getter; FcBlockStmt* setter; FcAccess access; bool isStatic; FcList* attributes; bool isOverride; bool accessExplicit; } FcPropertyDecl;
/* typeParams: the names in `class extends List<T>` (how the block names the class's type parameters; NULL: none written); elementParam: `T` of
 * `class extends T[]` (targetRef is then "array") */
typedef struct { FcStmt h; FcTypeRef* targetRef; FcList* members; FcList* typeParams; const char* elementParam;
    struct FcParser* again; /* the parser at the block's first member with the block's tokens (the block of an interface is read again for every class that implements it) */ } FcClassExtensionDecl;
typedef struct { FcStmt h; const char* name; FcList* members; } FcNamespaceDecl;

/* a node from the arena: the fields from a compound literal (`FC_NEW(c, FcIfStmt, .h = {SK_IfStmt, src, line}, .condition = ...)`) */
#define FC_NEW(ctx, T, ...) ((T*)fcNodeDup((ctx), &(T){ __VA_ARGS__ }, sizeof(T)))
static inline void* fcNodeDup(FcCtx* c, const void* node, size_t size) { void* n = fcAlloc(c, size); memcpy(n, node, size); return n; }

void fcDumpProgram(FcCtx* c, FcBuf* out, FcList* program);
void fcDumpDeclared(FcBuf* out, const FcDeclaredWarning* w);

#endif
