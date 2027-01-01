/* native/forge/typechecker.c - the type checker: the
 * TC0xx warnings and errors, E4052, the ownership hints TC031/TC035/TC036, TC018 (setterclaims.c), and the tables the check leaves
 * for the bytecode compiler in ResolveResult (UnitChecks, LocalGuards, FixedCoercions, OverloadHints, MethodTypeArgs, ReceiverTypeArgs, the
 * expression trees, BitsOf, the proven members of `??.`, the derivation of `defined`: Derive). Here: the types, the members of the built-in types,
 * the state of the checker; the parts typechecker1.c ... typechecker4.c include one another.
 *
 * A static type is an immutable FcST from the arena; a changed one is a copy. */

#include <limits.h>

/* (one translation unit with the parser and the resolver: the names they share get a prefix here) */
#define Check tcCheck
#define InterfaceClosure tcInterfaceClosure
#define PlainName tcPlainName
static const char* fcAsciiLower(FcCtx* c, const char* s);

typedef enum FcSKind { STK_Dynamic, STK_Bool, STK_Int, STK_Float, STK_Char, STK_String, STK_Lambda, STK_Undefined, STK_Class, STK_Object, STK_Array, STK_Enum, STK_Word } FcSKind;
static const char* const fcSKindLower[] = { "any", "bool", "int", "float", "char", "string", "lambda", "undefined", "class", "object", "array", "enum", "word" };
static const char* const fcSKindName[] = { "Dynamic", "Bool", "Int", "Float", "Char", "String", "Lambda", "Undefined", "Class", "Object", "Array", "Enum", "Word" };
typedef enum FcNull { NUL_Unknown, NUL_Defined, NUL_Inferred, NUL_MayBeUndefined } FcNull;

typedef struct FcST FcST;
struct FcVarPin;
struct FcST {
    FcSKind kind;
    const char* cls;
    const FcST* element;
    int paramCount;
    const FcST* ret;
    FcList* params;     /* FcST* (NULL: none) */
    unsigned refs;      /* a lambda: which of its parameters are `ref` (bit i: the parameter i; at most 16 of a call can be) */
    FcList* args;       /* FcST* (NULL: none) */
    const FcU* unit;    /* NULL: not known */
    bool unitIsDimension;
    const char* typeParam;
    const char* paramName;   /* ... its name as written (`T`), for a message */
    bool raw, declaredAny;
    int wide;
    FcNull nul;
    int bits;
    bool eitherNumber;
    bool anyUnit;       /* declared with ': any' (a type argument `int : any`): no unit is demanded - what a lambda's parameter typed by it gets (ContextParamType) */
    bool lambdaShape;   /* a lambda type of a declaration (DeclaredLambda), not a selector or a name alone: its number of parameters is the one `(lambda<int> g)` checks */
    bool resultProven;    /* the type of a lambda written with a target: what it returns is proven to be what the target says (CallLambda, FlowOf) */
    bool writtenResult;   /* a lambda type whose result is a whole type as written (`int[]`), no type parameter in it: an `int` there has no unit (ResultTypeRef) */
    bool byteResult;   /* a lambda type whose result is written `byte`: what a call gives is one, checked at the call (CallLambda; the body gives an int) */
    bool plainResult;   /* a lambda type whose result is written `int` or `float`, without a unit: what a call gives has none (CallLambda) */
    bool selector;      /* a selector type (`lambda member<T>`, SPEC 8.13): its lambda's body names a member, it calls no method and refers to none */
    int required;       /* a lambda with default values (paramCount -1, params: all of them): the number of arguments it needs at least, + 1 (0: not known) */
    bool silent;        /* a dynamic value that comes from an error already reported, or from a `throw` (it has no value): it needs no cast (CheckDynamicAssignable) */
    bool closedArray;   /* an array of int, float, bool or char that has its element type for good (declared so, or `new int[n]`; not a literal): CheckArrayKeepsType */
    int elemBits;       /* closedArray: the width written for its elements (`int[8] a[]`: 8), 0: none */
    char literal;       /* the type of an array literal: 1 the run time types it by its elements (int, float: the plain kind), 2 it does not (word, a mixed one), 3 nor these: numbers with a unit only the values know; 0 another array */
    int argBits;        /* an array of int or float inside a type argument (`List<int[8][]>`): the width written for its elements, ST_PlainBits the plain kind (stArrayBits); 0: not known */
    const FcTypeRef* lambdaRef;   /* a lambda type of a declaration (lambdaShape): the type as written, for the run-time check of a store into it (lambdaStores) */
    struct FcVarPin* pin;         /* the type of a `var` (and of the elements of a `var` given an array literal): typed once, at its statement - FcVarPin, typechecker1.c */
    bool da;         /* a type argument written `defined` (`List<defined int>`): a type argument of its own - a value of it is never undefined (`nul` says so too) */
    bool frozen;     /* an array `frozen int xs[]` (docs/spec/FROZEN_ARRAYS.md): its elements never change; the arrays inside it are frozen too */
    bool computed;   /* (a type parameter: what a sum of its values gives - not certainly a value of it, typechecker3.c ComputedType) */
};
#define ST_INIT(k) { (k), NULL, NULL, -1, NULL, NULL, 0, NULL, NULL, false, NULL, NULL, false, false, 0, NUL_Unknown, 0, false }
static const FcST fcSTDynamic = ST_INIT(STK_Dynamic);
static const FcST fcSTNumber = { STK_Dynamic, NULL, NULL, -1, NULL, NULL, 0, NULL, NULL, false, NULL, NULL, false, false, 0, NUL_Unknown, 0, true };
static const FcST fcSTAny = { STK_Dynamic, NULL, NULL, -1, NULL, NULL, 0, NULL, NULL, false, NULL, NULL, false, true, 0, NUL_Unknown, 0, false };
static const FcST fcSTBool = ST_INIT(STK_Bool);
static const FcST fcSTInt = ST_INIT(STK_Int);
static const FcST fcSTWord = { STK_Word, NULL, NULL, -1, NULL, NULL, 0, NULL, &fcUnitlessU, false, NULL, NULL, true, false, 0, NUL_Unknown, 0, false };
static const FcST fcSTFloat = ST_INIT(STK_Float);
static const FcST fcSTChar = ST_INIT(STK_Char);
static const FcST fcSTString = ST_INIT(STK_String);
static const FcST fcSTLambda = ST_INIT(STK_Lambda);
static const FcST fcSTUndefined = ST_INIT(STK_Undefined);
static const FcST fcSTObject = ST_INIT(STK_Object);
#define ST_DYNAMIC (&fcSTDynamic)
#define ST_NUMBER (&fcSTNumber)
#define ST_ANY (&fcSTAny)
#define ST_BOOL (&fcSTBool)
#define ST_INT (&fcSTInt)
#define ST_WORD (&fcSTWord)
#define ST_FLOAT (&fcSTFloat)
#define ST_CHAR (&fcSTChar)
#define ST_STRING (&fcSTString)
#define ST_UNDEFINED (&fcSTUndefined)
#define ST_OBJECT (&fcSTObject)

static FcST* stCopy(FcCtx* c, const FcST* t) { FcST* r = (FcST*)fcAlloc(c, sizeof *r); *r = *t; return r; }
static bool stIsValueKind(const FcST* t) { return t->kind == STK_Int || t->kind == STK_Float || t->kind == STK_Bool || t->kind == STK_Word || t->kind == STK_Char; }
static bool stIsNumber(const FcST* t) { return t->kind == STK_Int || t->kind == STK_Float; }
static bool stIsDynamic(const FcST* t) { return t->kind == STK_Dynamic; }
static const FcST* stWithNull(FcCtx* c, const FcST* t, FcNull n) { FcST* r; if (n == t->nul) return t; r = stCopy(c, t); r->nul = n; return r; }
static const FcST* stWithUnit(FcCtx* c, const FcST* t, const FcU* unit, bool dimensionOnly) { FcST* r = stCopy(c, t); r->unit = unit; r->unitIsDimension = dimensionOnly; r->anyUnit = false; return r; }
/* a number declared `int : any`: its type is known, it takes and gives every unit - not one whose unit is only not known here (unit NULL) */
static const FcST* stWithAnyUnit(FcCtx* c, const FcST* t) { FcST* r = stCopy(c, t); r->unit = NULL; r->unitIsDimension = false; r->anyUnit = true; return r; }
static const FcST* stArrayOf(FcCtx* c, const FcST* element) { FcST* r = stCopy(c, ST_DYNAMIC); r->kind = STK_Array; r->element = element; return r; }
/* The width written for the elements of an array of numbers, ST_PlainBits: the plain kind - none written, `float[64]`, and `int[64]` unless the `int` of the
 * program is narrower (FcCtx.wideElems: then it is a width of its own, as `int[32]` is) */
#define ST_PlainBits 255
static int stArrayBits(const FcCtx* c, const FcST* element, int width) { return width == 0 || (width == 64 && !(c->wideElems && element->kind == STK_Int)) ? ST_PlainBits : width; }
/* The type of an array as a type of its own (a cast, a type argument, the parameter of a lambda type) says no more than its element type: it does not know the array is closed (closedArray) */
static const FcST* stOpenArray(FcCtx* c, const FcST* t) {
    FcST* r;
    if (t->kind != STK_Array || t->element == NULL) return t;
    r = stCopy(c, t);
    if (t->closedArray && stIsNumber(t->element)) r->argBits = stArrayBits(c, t->element, t->elemBits);   /* (the width stays known: a `List<int[8][]>` is no `List<int[]>`) */
    else if (stIsNumber(t->element) && !t->element->raw && stArrayBits(c, t->element, t->element->bits) != ST_PlainBits) {   /* (the `T[]` of a `List<T[]>` whose `T` is `int[8]`: the same type as an `int[8][]` written) */
        FcST* e = stCopy(c, t->element);
        e->bits = 0;
        if (e->unit && !e->anyUnit && fcUIsUnitless(e->unit)) e->unit = NULL;   /* (written so it says none) */
        r->element = e;
        r->argBits = t->element->bits;
    }
    r->closedArray = false;
    r->literal = 0;
    r->elemBits = 0;
    r->element = stOpenArray(c, r->element);
    return r;
}
static const FcST* stClassOf(FcCtx* c, const char* name, FcList* args) { FcST* r = stCopy(c, ST_DYNAMIC); r->kind = STK_Class; r->cls = name; r->args = args; return r; }
static const FcST* stEnumOf(FcCtx* c, const char* name) { FcST* r = stCopy(c, ST_DYNAMIC); r->kind = STK_Enum; r->cls = name; return r; }
static const FcST* stLambdaOf(FcCtx* c, int paramCount, const FcST* returns, FcList* parameters) {
    FcST* r = stCopy(c, ST_DYNAMIC);
    r->kind = STK_Lambda; r->paramCount = paramCount; r->ret = returns; r->params = parameters;
    return r;
}
static bool stEq(const FcST* a, const FcST* b);
static bool stListEq(const FcList* a, const FcList* b) {
    int i;
    if (!a || !b) return a == b;
    if (a->count != b->count) return false;
    for (i = 0; i < a->count; i++) if (((const FcST*)a->items[i])->da != ((const FcST*)b->items[i])->da || !stEq((const FcST*)a->items[i], (const FcST*)b->items[i])) return false;
    return true;
}
/* what a type parameter gets from a value (not from a type argument), what is no type argument: without the `defined` of one */
static const FcST* stNoDa(FcCtx* c, const FcST* t) {
    FcST* r;
    if (!t->da) return t;
    r = stCopy(c, t);
    r->da = false;
    if (r->kind == STK_Array && r->element && r->element->nul == NUL_Defined) { FcST* e = stCopy(c, r->element); e->nul = NUL_Unknown; r->element = e; }   /* (an `int[]`: `defined` said it of its elements) */
    return r;
}
/* StaticType.Equals: the kind, the class, the element, the signature, the type arguments, the unit (not Null, Raw, Wide, ...) */
static bool stEq(const FcST* a, const FcST* b) {
    if (a == b) return true;
    if (!a || !b) return false;
    if (a->kind != b->kind || !streq0(a->cls, b->cls) || !stEq(a->element, b->element) || a->paramCount != b->paramCount || a->refs != b->refs || !stEq(a->ret, b->ret)) return false;
    if (a->frozen != b->frozen) return false;
    if (!stListEq(a->params, b->params) || !stListEq(a->args, b->args)) return false;
    if (a->unit == NULL || b->unit == NULL) { if (a->unit != b->unit) return false; }
    else if (!fcUEquals(a->unit, b->unit)) return false;
    return a->unitIsDimension == b->unitIsDimension;
}
/* StaticType.ToString. stGenericHook (set by the type checker around the text of a message, S_): a generic class without type arguments is written
 * `generic List`, at every depth (`List<generic List>`). */
static bool (*stGenericHook)(void* self, const FcST* t);
static void* stGenericSelf;
static void stText(FcCtx* c, FcBuf* b, const FcST* t);
/* the width a number has as a type argument (`List<int[16]>`): 0 the plain kind - `float[64]` is it, `int[64]` where the program's `int` has 64 bits, as the elements of an array are -; a `byte` is `raw` */
static int stArgWidth(const FcCtx* c, const FcST* x) { return (x->kind == STK_Int || x->kind == STK_Float) && !x->raw && stArrayBits(c, x, x->bits) != ST_PlainBits ? x->bits : 0; }
/* the element of an array as a type argument (`T` of `class extends T[]`, of a `T a[]` parameter, of an `IEnumerable<T>` that takes the array): with the
 * width written for its elements - the `T` of an `int[16] a[]` is `int[16]` -, and without a unit where none is written */
static const FcST* stElementArg(FcCtx* c, const FcST* a) {
    const FcST* e = a->element;
    FcST* r;
    int width = a->closedArray ? a->elemBits : a->argBits;   /* (an array that is a type argument, the `int[8][]` of a `List<int[8][]>`: stOpenArray keeps its width there) */
    int bits = e == NULL || stArrayBits(c, e, width) == ST_PlainBits ? 0 : width;
    bool plain;   /* (an `int a[]` holds numbers without a unit, the run time refuses another one: the type argument says so - `int`, not `int : any`) */
    if (e == NULL || !(a->closedArray || a->argBits) || (e->kind != STK_Int && e->kind != STK_Float) || e->raw) return e;
    plain = e->unit == NULL && !e->anyUnit;
    if (!plain && (bits == 0 || e->bits)) return e;
    r = stCopy(c, e);
    if (plain) { r->unit = FC_UNITLESS; r->unitIsDimension = false; }
    if (!r->bits) r->bits = bits;
    return r;
}
/* a frozen array as the plain one, with the arrays inside it (a text says `frozen` once) */
static const FcST* stThawed(FcCtx* c, const FcST* t) {
    FcST* r;
    if (t->kind != STK_Array || !t->frozen) return t;
    r = stCopy(c, t);
    r->frozen = false;
    if (r->element) r->element = stThawed(c, r->element);
    return r;
}
/* a type argument: a number with its width */
static void stArgText(FcCtx* c, FcBuf* b, const FcST* t) {
    if (t->kind == STK_Array && t->frozen && t->da) { fcBufStr(b, "frozen "); t = stThawed(c, t); }
    if (t->da) fcBufStr(b, "defined ");
    if (t->paramName) { fcBufStr(b, t->paramName); return; }
    if (!stArgWidth(c, t)) stText(c, b, t); else fcBufFmt(b, "%s[%d]", fcSKindLower[t->kind], t->bits);
    if (t->anyUnit && stIsNumber(t)) { fcBufStr(b, " : any"); return; }   /* (a `List<int : any>` is no `List<int>`) */
    if (!stArgWidth(c, t)) return;
    if (t->unit && !fcUIsUnitless(t->unit)) { fcBufStr(b, t->unitIsDimension ? " : any " : " : "); fcBufStr(b, fcUText(c, t->unit)); }
}
static void stText(FcCtx* c, FcBuf* b, const FcST* t) {
    int i;
    switch (t->kind) {
        case STK_Class:
            if (stGenericHook != NULL && stGenericHook(stGenericSelf, t)) fcBufStr(b, "generic ");
            fcBufStr(b, fcPlainName(c, t->cls));
            if (t->args && t->args->count > 0) {
                fcBufChar(b, '<');
                for (i = 0; i < t->args->count; i++) { if (i) fcBufStr(b, ", "); stArgText(c, b, (const FcST*)t->args->items[i]); }
                fcBufChar(b, '>');
            }
            return;
        case STK_Object: fcBufStr(b, "class"); return;
        case STK_Enum: fcBufStr(b, t->cls); return;
        case STK_Dynamic: fcBufStr(b, "any"); return;
        case STK_Array:
            if (t->frozen) { fcBufStr(b, "frozen "); stText(c, b, stThawed(c, t)); return; }
            if (t->element->kind == STK_Array && t->element->frozen) { fcBufChar(b, '('); stText(c, b, t->element); fcBufStr(b, ")[]"); return; }
            if (t->argBits && t->argBits != ST_PlainBits) { FcST* e = stCopy(c, t->element); e->bits = t->argBits; stArgText(c, b, e); }
            else if (t->element->anyUnit && stIsNumber(t->element)) stArgText(c, b, t->element);   /* ("int : any[]" is no "int[]") */
            else if (t->element->paramName) fcBufStr(b, t->element->paramName);
            else stText(c, b, t->element);
            fcBufStr(b, "[]"); return;
        case STK_Lambda:
            if (t->ret) { stText(c, b, t->ret); if (t->ret->anyUnit && stIsNumber(t->ret)) fcBufStr(b, " : any"); fcBufChar(b, ' '); }
            fcBufStr(b, "lambda");
            if (t->paramCount > 0 || (t->required > 0 && t->params && t->params->count > 0)) {
                int n = t->paramCount > 0 ? t->paramCount : t->params->count;   /* (a lambda with default values: all of its parameters, those with one marked `= ...`) */
                fcBufChar(b, '<');
                for (i = 0; i < n; i++) {
                    if (i) fcBufStr(b, ", ");
                    if (i < 32 && ((t->refs >> i) & 1u)) fcBufStr(b, "ref ");
                    if (t->params) { if (i < t->params->count) stText(c, b, (const FcST*)t->params->items[i]); }
                    else fcBufStr(b, "any");
                    if (t->paramCount < 0 && i >= t->required - 1) fcBufStr(b, " = ...");
                }
                fcBufChar(b, '>');
            }
            return;
        default:
            if (t->kind == STK_Int && t->raw) { fcBufStr(b, "byte"); return; }
            fcBufStr(b, fcSKindLower[t->kind]);
            if (t->unit && !fcUIsUnitless(t->unit)) { fcBufStr(b, t->unitIsDimension ? " : any " : " : "); fcBufStr(b, fcUText(c, t->unit)); }
            return;
    }
}
static const char* stArgTextOf(FcCtx* c, const FcST* t) { FcBuf b = {0}; fcBufStr(&b, ""); stArgText(c, &b, t); return fcBufDone(c, &b); }
static const char* stStr(FcCtx* c, const FcST* t) { FcBuf b = {0}; fcBufStr(&b, ""); stText(c, &b, t); return fcBufDone(c, &b); }

/* what a coercion (`x as T`, a unit) asks for */
typedef struct FcCoercionInfo { FcExpr* inner; bool wantsUnit; const char* explicitUnit; bool wantsType; int explicitType; bool relabelAuto; } FcCoercionInfo;   /* explicitType: a token type, -1 null */
static bool ciUnitIsAuto(const FcCoercionInfo* i) { return i->wantsUnit && i->explicitUnit == NULL; }
static bool ciTypeIsAuto(const FcCoercionInfo* i) { return i->wantsType && i->explicitType < 0; }
static bool ciRequestsAnyAuto(const FcCoercionInfo* i) { return ciUnitIsAuto(i) || ciTypeIsAuto(i); }
static FcCoercionInfo fcAnalyzeCoercion(FcExpr* expr) {
    FcCoercionInfo info;
    FcExpr* current = expr;
    memset(&info, 0, sizeof info);
    info.explicitType = -1;
    for (;;) {
        if (current->kind == EK_UnitCoerceExpr && (!((FcUnitCoerceExpr*)current)->relabel || ((FcUnitCoerceExpr*)current)->targetUnitName == NULL)) {
            FcUnitCoerceExpr* uc = (FcUnitCoerceExpr*)current;
            info.wantsUnit = true;
            info.explicitUnit = uc->targetUnitName;
            if (uc->relabel) info.relabelAuto = true;
            current = uc->operand;
        } else if (current->kind == EK_TypeCoerceExpr && ((FcTypeCoerceExpr*)current)->targetClass == NULL && ((FcTypeCoerceExpr*)current)->width == 0
                   && ((FcTypeCoerceExpr*)current)->targetTypeKeyword != TT_KwWord && !((FcTypeCoerceExpr*)current)->cut) {
            FcTypeCoerceExpr* tc = (FcTypeCoerceExpr*)current;
            info.wantsType = true;
            info.explicitType = tc->targetTypeKeyword;
            current = tc->operand;
        } else break;
    }
    info.inner = current;
    return info;
}

/* the kinds of values asked here */
typedef enum FcVK { FVK_String, FVK_Char, FVK_Int, FVK_Array, FVK_Buffer, FVK_Lambda } FcVK;
static bool fcIsOwnership(const char* n) { return streq0(n, "TakeTo") || streq0(n, "TakeLocal") || streq0(n, "TakeUpwards") || streq0(n, "TakeGlobal"); }
static bool fcBufferMethodsHas(const char* name);
static bool fcBuiltinHas(FcVK kind, bool isEnum, const char* name) {
    if (streq0(name, "ToString")) return true;
    switch (kind) {
        case FVK_String: return streq0(name, "Length") || streq0(name, "length") || streq0(name, "Count") || streq0(name, "ToBytes") || streq0(name, "ToUnicode");
        case FVK_Char: return streq0(name, "ToByte") || streq0(name, "ToUnicode");
        case FVK_Int: return streq0(name, "ToChar") || (isEnum && (streq0(name, "ToString") || streq0(name, "HasFlag")));
        case FVK_Array: return fcIsOwnership(name) || streq0(name, "Length") || streq0(name, "length") || streq0(name, "Count") || streq0(name, "GetEnumerator");
        case FVK_Buffer: return fcIsOwnership(name) || streq0(name, "Length") || streq0(name, "length") || streq0(name, "Count") || streq0(name, "littleEndian") || streq0(name, "GetEnumerator")
            || streq0(name, "ToString") || streq0(name, "ToUnicode") || streq0(name, "ToUnicodeChar") || streq0(name, "ToLittleEndian") || streq0(name, "ToBigEndian") || fcBufferMethodsHas(name);
        case FVK_Lambda: return fcIsOwnership(name);
    }
    return false;
}

#include "typechecker1.c"
