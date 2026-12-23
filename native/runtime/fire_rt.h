/* fire native runtime - the core that the code `fire.Native` generates from the bytecode is built on.
 *
 * Design rules (see docs/spec/NATIVE_BACKEND.md):
 *  * Same semantics as the C# VM; the test suite runs programs on both and compares the output.
 *  * Plain C11 (no exceptions, no RTTI, no C++): the generated program is C and builds with any C compiler - gcc, clang, MSVC, TinyCC, the compilers of
 *    microcontrollers. The file compiles as C++ as well: the natives of packages that are written in C++ include it (their functions are then in namespace
 *    `fire`, with C linkage, so that the C program and the C++ packages share one runtime).
 *  * Every operation has an inline fast path that the compiler can fold when the operand kinds are known at compile time (they usually are:
 *    `var i = 0` is an Int constant), and a cold slow path for everything else.
 *
 * Header-only: the functions are `static inline`; the global state (the unit table, the handle table, the state of the threads, ...) is defined in exactly one
 * translation unit, the one that defines FIRE_RT_IMPLEMENTATION before it includes this file (the generated program, or the library of a package for the VM). */
#ifndef FIRE_RT_H
#define FIRE_RT_H

/* (POSIX: clock_gettime, nanosleep, pthreads - before the first system header) */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE) && !defined(_GNU_SOURCE) && !defined(__APPLE__)
#define _POSIX_C_SOURCE 200809L
#endif

#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef FIRE_LIBRARY
#include "fire_pkg_abi.h"   /* (the library for the VM: the host structure) */
#endif
/* The dialect of the C compiler (attributes, thread-local storage, checks when compiling): one small file per compiler family, cc/fire_cc_*.h. */
#include "cc/fire_cc.h"

/* The platform layer (docs/spec/NATIVE_BACKEND.md, "Plattformschicht"): everything that depends on the operating system or the board - exit, clock, and for fire
 * threads the mutex, the condition variable, the thread and where the per-thread state lives - is one header per platform package. The generated file names
 * it (FIRE_PLATFORM_HEADER, from the target configuration); without a name the host's own is taken. */
/* What the platform layer keeps once per program (the scheduler of fire, the coroutine of a worker, the key of the thread slots of TinyCC): a static of the one
 * file - a program in several translation units (FIRE_SPLIT, docs/spec/NATIVE_SPLIT.md) defines it in unit 0 (FIRE_RT_IMPLEMENTATION), the others declare it.
 * `FIRE_ONCE T name FIRE_ONCE_INIT(value);` */
#if !defined(FIRE_SPLIT)
#define FIRE_ONCE static
#define FIRE_ONCE_INIT(value) = value
#elif defined(FIRE_RT_IMPLEMENTATION)
#define FIRE_ONCE
#define FIRE_ONCE_INIT(value) = value
#else
#define FIRE_ONCE extern
#define FIRE_ONCE_INIT(value)
#endif
#ifndef FIRE_PLATFORM_HEADER
#if defined(_WIN32)
#define FIRE_PLATFORM_HEADER "platform/windows/fire_platform.h"
#else
#define FIRE_PLATFORM_HEADER "platform/posix/fire_platform.h"
#endif
#endif
#include FIRE_PLATFORM_HEADER

/* Without the GIL (docs/ROADMAP_TASKS.md step 1): fire code runs on all cores, the shared parts have locks of their own (the slot table, the tables of the
 * threads, the lock of the globals, a lock per package; strings are copied where they cross to another thread). The default where the threads of the
 * platform are real ones (FIRE_PLAT_PARALLEL: posix, windows) and the compiler has atomics - also a program of modules (linkage static/shared,
 * FIRE_MODULES: the locks of the packages by name, FIRE_PKG_NAMED; the DLLs of Windows, FIRE_DLL: tasks too, see below) and a debug build (the
 * debugger has a stopped thread read the values it shows itself, under its own locks - fire_debug.h "without the GIL"); a scheduler of fire itself (dos,
 * win16, wasm) and FreeRTOS (FIRE_TLS_STRUCT) keep it. FIRE_GIL keeps it anywhere. */
#if defined(FIRE_THREADS) && defined(FIRE_PLAT_PARALLEL) && !defined(FIRE_GIL) && !defined(FIRE_NO_GIL) \
    && !defined(FIRE_TLS_STRUCT) && (defined(__GNUC__) || defined(__clang__) || defined(_MSC_VER) || defined(FIRE_PLAT_ASM_ATOMICS))
#define FIRE_NO_GIL 1
#endif
#if defined(FIRE_GIL) && defined(FIRE_NO_GIL)
#undef FIRE_NO_GIL
#endif
/* The state of a strand (g_unwind, the temporary pool, the handlers, ... - FIRE_THREAD_VARS) per task, not per thread (docs/ROADMAP_TASKS.md step 2): a task
 * may go on on another worker after a switch, so its state is a structure of its own and the worker holds only the current one (fire_curTask, one pointer of
 * thread-local storage - a pointer read before a switch is still the task's after it, unlike the address of a thread-local variable). The default without
 * the GIL; FIRE_TLS_VARS keeps the thread-local variables. FIRE_TLS_STRUCT (no thread-local storage of the compiler: FreeRTOS, TinyCC, the scheduler of
 * fire itself) have structures of their own already. FIRE_DLL (linkage "shared" on Windows) has tasks too: the functions of this header are compiled into
 * every DLL (static inline), but the data of the scheduler is the runtime DLL's (FIRE_RT_DATA) and the pointers that are per system thread - the running
 * task, the worker, the worker's coroutine - are slots of one block per thread in the runtime DLL (FIRE_TLS_DLL, fire_platform_win32.h: __declspec(thread)
 * cannot be imported, and a variable of every DLL would be another one); with the GIL or TinyCC it keeps one system thread per fire thread and the state of a
 * thread is the runtime DLL's block of the calling thread (fire_tl()). */
#if defined(FIRE_NO_GIL) && !defined(FIRE_TLS_STRUCT) && (!defined(FIRE_DLL) || defined(FIRE_TLS_DLL)) && !defined(FIRE_TLS_VARS)
#define FIRE_TASK_STATE 1
#endif
/* Tasks (docs/ROADMAP_TASKS.md step 3): a fire thread is a task - a coroutine with a stack of its own - on a pool of workers (as many as the machine has
 * cores; more while some wait in a native). Where the platform has coroutines (FIRE_PLAT_CORO: posix, windows) and the state is per task; FIRE_NO_TASKS
 * keeps one system thread per fire thread. */
#if defined(FIRE_TASK_STATE) && defined(FIRE_PLAT_CORO) && !defined(FIRE_NO_TASKS)
#define FIRE_TASKS 1
#endif

FIRE_CC_RUNTIME_BEGIN
#define FIRE_FN static inline

/* Without an optimiser (docs/spec/NATIVE_BACKEND.md, "Ohne Optimierung"): a C compiler that does not optimise - gcc and clang at -O0 (`__NO_INLINE__`), TinyCC -
 * makes a real call of every small function below and passes a 16-byte Value through memory, where the program builds a number, tests a handle or reaches a field;
 * the generated code, made of such calls, runs 10 to 30 times slower than at -O2. The functions whose body is one expression are macros there, right behind their
 * definition: the same expression in place (the function stays: its address can be taken, the call with parentheses around the name is the function). Nothing
 * changes with an optimiser (the same instructions) and not for MSVC or C++ (compound literals; MSVC has /Od only with the debug build, which keeps its calls).
 * A macro of this kind evaluates its argument once - where it does not (leafAlive, leave: the end of the file) the argument is a name or `&name`.
 * FIRE_NO_UNOPT_MACROS switches them off (to find out whether a failure is one of them). */
#if !defined(FIRE_NO_UNOPT_MACROS) && !defined(__cplusplus) && (defined(__TINYC__) || (defined(__GNUC__) && defined(__NO_INLINE__)))
#define FIRE_UNOPT_MACROS 1
#endif

/* Thread-local storage of the compiler (only with fire threads; FIRE_TLS_STRUCT platforms keep the state on the task instead). */
#if defined(FIRE_THREADS) && !defined(FIRE_TLS_STRUCT) && !defined(FIRE_TLS_EMULATED)
#define FIRE_TLS FIRE_TLS_KEYWORD
#define FIRE_TLS_REAL 1
#else
#define FIRE_TLS
#endif
/* (a cache that is per thread where the compiler has thread-local storage; with fire threads and without it, none - a static would be shared) */
#if defined(FIRE_THREADS) && !defined(FIRE_TLS_REAL)
#define FIRE_TLS_CACHE(type, name, n) type name[1] = {{0}}
#define FIRE_TLS_CACHE_MASK(n) 0u
#else
#define FIRE_TLS_CACHE(type, name, n) static FIRE_TLS type name[n]
#define FIRE_TLS_CACHE_MASK(n) ((n) - 1u)
#endif

/* Linkage "shared" on Windows (FIRE_DLL, docs/spec/NATIVE_BACKEND.md "Getrennte Übersetzung"): the runtime is a DLL of its own (FIRE_DLL_RUNTIME: the translation unit that
 * is it), the program and the DLLs of the library modules import its state (FIRE_RT_DATA) and functions (FIRE_RT_FN). A DLL cannot import from the program: what the
 * runtime or a module calls of the program's code (the hooks: makeClassError, the JSON tables, ...) and the program's data (g_dimNames, the tables of the modules) are
 * pointers in the DLL (FIRE_DLL_LINKED: the generated head names them `(*fire_hp_name)`), filled by its fire_link_* function from the program's table when it starts. */
#if defined(FIRE_DLL_RUNTIME)
#define FIRE_RT_DATA __declspec(dllexport)
#define FIRE_RT_FN __declspec(dllexport)
#elif defined(FIRE_DLL)
#define FIRE_RT_DATA __declspec(dllimport)
#define FIRE_RT_FN
#else
#define FIRE_RT_DATA
#define FIRE_RT_FN
#endif
#if defined(FIRE_DLL_LINKED) && !defined(FIRE_DLL_LINKED_ELSEWHERE)
#define FIRE_HOST_EXTERN   /* (a pointer of this DLL, see above) */
#else   /* (FIRE_DLL_LINKED_ELSEWHERE: the natives in C++ of a fire plugin - the pointers are those of its C file) */
#define FIRE_HOST_EXTERN extern
#endif
#ifdef __cplusplus
#define FIRE_BEGIN extern "C" { namespace fire {
#define FIRE_END } }
#define FIRE_STATIC_ASSERT(c, m) static_assert(c, m)
#else
#define FIRE_BEGIN
#define FIRE_END
#define FIRE_STATIC_ASSERT(c, m) FIRE_STATIC_ASSERT_C(c, m)
#endif

/* Optional arguments (`Int(5)`, `Int(5, unit)`): the macro picks the function by the number of arguments. */
#define FIRE_EXPAND(x) x
#define FIRE_PICK2(_1, _2, NAME, ...) NAME

FIRE_BEGIN

/* A UTF-16 code unit (the characters of a string, like the VM). */
#ifdef __cplusplus
typedef char16_t fire_char16;
#else
typedef uint16_t fire_char16;
#endif

/* Precision of `float`: double by default, `float` when the program is generated with `#floatwidth 32` (the generator then defines FIRE_FLOAT32). The C# VM
 * rounds every float result to 32 bits in that mode, so both give the same numbers. */
#ifdef FIRE_FLOAT32
typedef float Real;
#else
typedef double Real;
#endif

#ifdef FIRE_DEBUG
FIRE_RT_FN void fire_dbgExited(int code);   /* the debugger hears that the program ends (fire_debug.h) */
#endif
/* A debug build on a PC with a COM port (dos16, dos32: FIRE_DEBUG_TRANSPORT_COM, fire_debug.h): the console output of the program goes over the line, between the
 * frames of the agent, once the agent is connected (and onto the screen as before) (bios16: its console is COM1 already). Everything the program writes to stdout or stderr goes through fire_conWrite. */
#if defined(FIRE_DEBUG_TRANSPORT_COM) && !defined(FIRE_TARGET_BIOS16) && !defined(FIRE_TARGET_BIOS16_DOS)
#define FIRE_DEBUG_CONSOLE_CAPTURE 1
extern FIRE_RT_DATA volatile int g_dbgConsole;
FIRE_RT_FN void fire_dbgConsole(const void* p, int64_t n, FILE* f);   /* (over the line and onto the screen) */
static inline size_t fire_conWrite(const void* p, size_t size, size_t n, FILE* f) {
    if (g_dbgConsole && (f == stdout || f == stderr)) { fire_dbgConsole(p, (int64_t)size * (int64_t)n, f); return n; }
    return fwrite(p, size, n, f);
}
#else
#define fire_conWrite fwrite
#endif
#ifdef FIRE_VM
/* The VM in C (native/vm, docs/spec/VM_SPIKE.md): what would end the process ends the running script only - the VM goes back to the code that started it
 * (ROADMAP_C_PORT L6: no exit, no fatal for the host). */
FIRE_NORETURN void fire_vmExit(int code);
void fire_vmNoteError(const char* message);   /* (an error of the runtime as data for the host of libfirevm, fire_embed.h; before it is printed) */
#endif
/* Ends the process. With threads the other threads must not run static destructors under their feet: no cleanup, only the streams are flushed. */
FIRE_NORETURN FIRE_FN void exitNow(int code) {
#ifdef FIRE_DEBUG
    fire_dbgExited(code);
#endif
    fflush(stdout);
    fflush(stderr);
#ifdef FIRE_VM
    fire_vmExit(code);
#endif
    fire_plat_exit(code);
}

/* The kinds of a value. A pointer has one kind per target (see "`ref` parameters"): a variable or a field, an element of a byte buffer, an element of an
 * array. They follow one another, so that `isPtr` is a single comparison. */
enum { K_Bool, K_Int, K_Float, K_Char, K_String, K_Class, K_Lambda, K_PtrVar, K_PtrByte, K_PtrElem, K_Array, K_Buffer, K_Undefined, K_Word, K_PtrField };
/* (K_PtrField: a pointer to a field declared `defined` - a packed C number or a Value slot, written like an assignment to the field: fieldPtrV) */
#define FIRE_IS_PTR_KIND(k) ((unsigned)(k) - (unsigned)K_PtrVar <= (unsigned)(K_PtrElem - K_PtrVar) || (k) == K_PtrField)

/* The width of `int`: 64 bits, 32 when the program is generated with `#intwidth 32` (FIRE_INT32; SPEC 8.2.1), 16 with `#intwidth 16` (FIRE_INT16: the
 * storage stays 32 bits - the field also holds chars up to 10FFFFh - and every int that is made is cut to 16, FIRE_INT_CUT). An operation computes in 64 bits
 * (the operands are widened) and the result is cut when it is stored - like the VM, which cuts every int it makes. */
#ifdef FIRE_INT16
#ifndef FIRE_INT32
#define FIRE_INT32 1
#endif
#define FIRE_INT_CUT(v) ((int64_t)(int16_t)(v))
#elif defined(FIRE_INT32)
#define FIRE_INT_CUT(v) ((int64_t)(int32_t)(v))
#else
#define FIRE_INT_CUT(v) ((int64_t)(v))
#endif
#ifdef FIRE_INT32
typedef int32_t FireInt;
typedef uint32_t FireUInt;   /* (the arithmetic of the generator's scalar ints: it wraps like FIRE_INT_CUT) */
#define FIRE_FIREINT_BITS 32
#define FIRE_INT_UNDEF INT32_MIN   /* (an `undefined` element of a packed int array; a real INT32_MIN is marked in `real`) */
#else
typedef int64_t FireInt;
typedef uint64_t FireUInt;
#define FIRE_INT_UNDEF INT64_MIN
#define FIRE_FIREINT_BITS 64
#endif
/* `<<` and `>>` of the generator's scalar ints, as shl/shr compute them (in 64 bits, the count & 63, then cut to the program's int) - a C shift by the
 * whole width or more is undefined */
#define FIRE_SCALAR_SHL(a, s) ((int)((s) & 63) >= FIRE_FIREINT_BITS ? (FireInt)0 : (FireInt)((FireUInt)(a) << ((s) & 63)))
#define FIRE_SCALAR_SHR(a, s) ((int)((s) & 63) >= FIRE_FIREINT_BITS ? (FireInt)((a) < 0 ? -1 : 0) : (FireInt)((a) >> ((s) & 63)))
/* `>>>` of them: the logical shift right in the width of the program's int (Value.ShiftRightLogical) */
#define FIRE_SCALAR_USHR(a, s) ((int)((s) & 63) >= FIRE_FIREINT_BITS ? (FireInt)0 : (FireInt)((FireUInt)(a) >> ((s) & 63)))

/* `word` (SPEC 8.10): the machine word of the target, unsigned, without a unit - K_Word, its bits in `w` (zero above the width). The generator defines
 * FIRE_WORD_BITS from the target (`wordWidth`); without it (a package library for the VM) the width of a pointer. An operation on words wraps at the
 * width (wordOp). */
#if defined(FIRE_WORD_DYNAMIC)
/* (the VM in C: the width of the program it runs - `wordWidth` of the program file, set by fireSetWordBits before it starts, as the C# VM's Value.WordBits;
 * a word is kept in 64 bits, its bits above the width zero) */
typedef uint64_t FireWord;
static int g_fireWordBits = 64;
static uint64_t g_fireWordMask = 0xFFFFFFFFFFFFFFFFull;
#define FIRE_WORD_BITS g_fireWordBits
#define FIRE_WORD_MASK g_fireWordMask
static void fireSetWordBits(int bits) {
    g_fireWordBits = bits == 16 || bits == 32 ? bits : 64;
    g_fireWordMask = g_fireWordBits == 64 ? 0xFFFFFFFFFFFFFFFFull : (1ull << g_fireWordBits) - 1;
}
#else
#ifndef FIRE_WORD_BITS
#if UINTPTR_MAX > 0xFFFFFFFFu
#define FIRE_WORD_BITS 64
#else
#define FIRE_WORD_BITS 32
#endif
#endif
#if FIRE_WORD_BITS == 16
typedef uint16_t FireWord;
#define FIRE_WORD_MASK 0xFFFFull
#elif FIRE_WORD_BITS == 32
typedef uint32_t FireWord;
#define FIRE_WORD_MASK 0xFFFFFFFFull
#elif FIRE_WORD_BITS == 64
typedef uint64_t FireWord;
#define FIRE_WORD_MASK 0xFFFFFFFFFFFFFFFFull
#else
#error "FIRE_WORD_BITS must be 16, 32 or 64"
#endif
#endif

/* A runtime value, trivially copyable, 16 bytes on every target: it holds whatever a variable of type `any` can hold - an int of 64 bits too (docs/spec/TYPES.md:
 * the type of a variable is fixed, a value that is statically narrow is stored narrow where its declaration says so; the value itself is always the wide one).
 * `kind` says what it is; `unit` indexes the program's unit table (0 = unitless) - for an object, array or buffer it is the slot of its handle and `reserved`
 * the generation (for an enum value `reserved` is its enum). `wide`: an int of an explicit width beyond the program's `int` (SPEC 8.2.1: `int[64]` with
 * `#intwidth 32`) - 64 or 32, 0 for an int of the program's width (Value._wide of the VM); an operation with such an operand computes in its width (IntOp). */
typedef struct Value {
    uint8_t kind;
    uint8_t wide;       /* K_Int: 0, 32 or 64 (see above); 0 for everything else */
    uint16_t reserved;
    uint32_t unit;
    union {
        int64_t i;      /* K_Int (cut to its width: FIRE_INT_CUT, IntW), K_Bool, K_Char */
        Real f;
        const void* p;
        uint64_t w;     /* K_Word */
    };
} Value;
FIRE_STATIC_ASSERT(sizeof(Value) == 16, "Value must stay 16 bytes");
#define FIRE_PAD0(r) (r).wide = 0;
typedef uint16_t FireGen;
#define FIRE_GEN_MASK 0xFFFFu
#define FIRE_UNIT_MAX 0xFFFFFFFFu
#define FIRE_SLOT_MAX 0xFFFFFFFEu
#define FIRE_UNIT_OFFSET(v) ((int32_t)(v).unit)
#define FIRE_VGEN(v) ((FireGen)(v).reserved)
#define FIRE_SETGEN(r, g) ((r).reserved = (FireGen)(g))
FIRE_FN bool isPtr(Value v) { return FIRE_IS_PTR_KIND(v.kind); }

/* The size of a header that values follow (arrays, objects, lambdas): rounded up so that the values behind it are aligned. */
#define FIRE_HDR(T) ((sizeof(T) + 7u) & ~(size_t)7u)

/* ---------------------------------------------------------------------------------------------------------------------
 * Construction
 * --------------------------------------------------------------------------------------------------------------------- */
FIRE_FN Value fire_IntU(int64_t v, uint32_t unit) { Value r; r.kind = K_Int; FIRE_PAD0(r) r.reserved = 0; r.unit = unit; r.i = FIRE_INT_CUT(v); return r; }
#ifdef FIRE_UNOPT_MACROS
#define fire_IntU(v, unit) ((Value){K_Int, 0, 0, (unit), {FIRE_INT_CUT(v)}})
#endif
/* An int that keeps the width `wide` (64, 32; 0: the program's) - Value.CutInt of the VM. Without `#intwidth` every int has 64 bits and the mark says nothing. */
#ifdef FIRE_INT32
FIRE_FN Value IntW(int64_t v, uint32_t unit, uint8_t wide) {
    Value r; r.kind = K_Int; r.wide = wide; r.reserved = 0; r.unit = unit;
    r.i = wide >= 64 ? v : wide == 32 ? (int64_t)(int32_t)v : FIRE_INT_CUT(v);
    return r;
}
/* The result of an operation on the ints `a` and `b`: in the wider of the widths they keep (Value.W). */
#define FIRE_W2(a, b) ((a).wide >= (b).wide ? (a).wide : (b).wide)
#define IntOp(v, unit, a, b) IntW((v), (unit), FIRE_W2(a, b))
#define IntOp1(v, unit, a) IntW((v), (unit), (a).wide)
/* A whole number from native code (a package; its ints have 64 bits): one that does not fit the program's int keeps its 64 bits (Value.MakeNativeInt) -
 * the native meant it (the ticks of a clock, the size of a file). */
FIRE_FN Value IntNativeU(int64_t v, uint32_t unit) { return IntW(v, unit, FIRE_INT_CUT(v) == v ? 0 : 64); }
#else
FIRE_FN Value IntW(int64_t v, uint32_t unit, uint8_t wide) { Value r = fire_IntU(v, unit); (void)wide; return r; }
#define IntOp(v, unit, a, b) fire_IntU((v), (unit))
#define IntOp1(v, unit, a) fire_IntU((v), (unit))
#define IntNativeU(v, unit) fire_IntU((v), (unit))
#endif
#define IntNative(v) IntNativeU((v), 0)
FIRE_FN Value fire_Int1(int64_t v) { return fire_IntU(v, 0); }
#ifdef FIRE_UNOPT_MACROS
#define fire_Int1(v) ((Value){K_Int, 0, 0, 0, {FIRE_INT_CUT(v)}})
#endif
FIRE_FN Value fire_FloatU(Real v, uint32_t unit) { Value r; r.kind = K_Float; FIRE_PAD0(r) r.reserved = 0; r.unit = unit; r.f = v; return r; }
#ifdef FIRE_UNOPT_MACROS
#define fire_FloatU(v, unit) ((Value){K_Float, 0, 0, (unit), {.f = (v)}})
#endif
FIRE_FN Value fire_Float1(Real v) { return fire_FloatU(v, 0); }
#ifdef FIRE_UNOPT_MACROS
#define fire_Float1(v) ((Value){K_Float, 0, 0, 0, {.f = (v)}})
#endif
FIRE_FN Value Bool(bool v) { Value r; r.kind = K_Bool; FIRE_PAD0(r) r.reserved = 0; r.unit = 0; r.i = v ? 1 : 0; return r; }
#ifdef FIRE_UNOPT_MACROS
#define Bool(v) ((Value){K_Bool, 0, 0, 0, {(v) ? 1 : 0}})
#endif
FIRE_FN Value Char(uint32_t c) { Value r; r.kind = K_Char; FIRE_PAD0(r) r.reserved = 0; r.unit = 0; r.i = c; return r; }
FIRE_FN Value UndefU(uint32_t unit) { Value r; r.kind = K_Undefined; FIRE_PAD0(r) r.reserved = 0; r.unit = unit; r.i = 0; return r; }
#ifdef FIRE_UNOPT_MACROS
#define UndefU(unit) ((Value){K_Undefined, 0, 0, (unit), {0}})
#endif
FIRE_FN Value Undef(void) { return UndefU(0); }
#ifdef FIRE_UNOPT_MACROS
#define Undef() ((Value){K_Undefined, 0, 0, 0, {0}})
#endif
/* A machine word (SPEC 8.10): the bits cut to FIRE_WORD_BITS. */
FIRE_FN Value WordV(uint64_t v) { Value r; r.kind = K_Word; FIRE_PAD0(r) r.reserved = 0; r.unit = 0; r.i = 0; r.w = (FireWord)(v & FIRE_WORD_MASK); return r; }

/* ---- Enums (docs/language/10-enums-and-namespaces.md): a value of an enum is an Int that carries the number of its enum (1-based) in `reserved`; the generated
 * program sets the table (fire_init). Every operation on whole numbers works on it as before (and gives a plain int: Int() clears `reserved`). */
typedef struct FireEnumMember { const char* name; int64_t value; } FireEnumMember;
typedef struct FireEnum { const char* name; uint8_t flags; const FireEnumMember* members; uint32_t count; } FireEnum;
extern FIRE_RT_DATA const FireEnum* g_enums;
extern FIRE_RT_DATA uint32_t g_enumCount;
/* A value of the enum `index` (1-based, the generated table). */
FIRE_FN Value EnumV(int64_t v, uint16_t index) { Value r; r.kind = K_Int; FIRE_PAD0(r) r.reserved = index; r.unit = 0; r.i = FIRE_INT_CUT(v); return r; }
/* The enum of a value (null: none). */
FIRE_FN const FireEnum* enumOf(Value v) { return v.kind == K_Int && v.reserved != 0 && v.reserved <= g_enumCount ? &g_enums[v.reserved - 1] : NULL; }
/* `undefined` as a constant initializer (a global or static of the generated program: C has no dynamic initialization) */
#define FIRE_UNDEF_INIT {K_Undefined, 0, 0, 0, {0}}
/* `Int(v)`, `Int(v, unit)`: an int of the program, cut to its width. Around the C of a package the generated file switches FIRE_INT_U/FIRE_INT_1 to the
 * native ints (IntNative: one that does not fit keeps its 64 bits - what the VM does with every int a native of a package returns, Value.MakeNativeInt). */
#define FIRE_INT_U fire_IntU
#define FIRE_INT_1 fire_Int1
#define Int(...) FIRE_EXPAND(FIRE_PICK2(__VA_ARGS__, FIRE_INT_U, FIRE_INT_1, 0)(__VA_ARGS__))
#define Float(...) FIRE_EXPAND(FIRE_PICK2(__VA_ARGS__, fire_FloatU, fire_Float1, 0)(__VA_ARGS__))

/* ---------------------------------------------------------------------------------------------------------------------
 * The state of an exception that is unwinding the stack (see the exceptions section): every generated function checks the flag after a call that can throw
 * and, if it is set, leaves its scopes and returns.
 * --------------------------------------------------------------------------------------------------------------------- */
/* (UW_DEFER: an exception of a callback that a native of a package called, kept until the native returns - fire_cbCall; SPEC 8.1.4) */
enum { UW_NONE, UW_JUMP, UW_RETURN, UW_RETHROW, UW_RESUME, UW_LEAVE, UW_DEFER };
typedef struct Handler Handler;
typedef struct UnwindState {
    uint8_t active;
    uint8_t kind;
    Handler* target;      /* the frame that is being unwound to */
    Value value;          /* the exception, the return value or the resume value */
    uint32_t label;       /* JUMP: the bytecode address to continue at */
    uint64_t token;       /* RESUME: which throw is resumed */
    Value regs[4];        /* JUMP: operand stack slots that the jump takes along (the completion of a finally block) */
} UnwindState;

/* The temporary pool: every entry holds one count of a reference value; a scope releases the entries above its mark when it ends. (One pool per thread of
 * execution.) */
typedef struct Ref Ref;
typedef struct Pool {
    Ref** items;
    uint32_t top;
    uint32_t cap;
} Pool;

/* ---- The state of one thread of execution. One list, two ways to hold it: thread-local variables (hosts), or - FIRE_TLS_STRUCT, for platforms whose
 * compiler has no thread-local storage, like FreeRTOS tasks - the members of one structure that the platform hangs on the task (`fire_tls_get/set`) and names
 * that expand to `fire_tl()->name`. Without threads they are plain globals. */
typedef struct OwnList OwnList;
typedef struct Pending Pending;
typedef struct SectionReq SectionReq;
/* The last error of a bridge function (IO, devices): a code and a message, one per thread (the prelude asks for it right after the call). */
typedef struct BridgeError { int32_t code; char message[176]; } BridgeError;
typedef struct Owned Owned;
/* The objects that are destroyed while a destroy batch runs (see `destroy`): their memory is freed when the batch ends, so that a destructor can still look at an
 * object that was destroyed before it (the order in a scope is the order of creation: a writer's destructor flushes a stream that is already destroyed). */
/* The arrays and buffers destroyed in the batch wait the same way (`leaves`: their memory and their elements; a destructor of the batch still reads them, SPEC
 * 2.3) - in a list of their own, not through `next`: a destructor may hand one to an owner for a moment (`batchEnd` takes it out again). */
#define FIRE_ZOMBIE_FEW 8
typedef struct Zombies { Owned* head; int32_t depth; uint32_t nleaves, capLeaves; Owned** more; Owned* few[FIRE_ZOMBIE_FEW]; int32_t quiet; } Zombies;
/* Property accessors (SPEC 2.2 "Ownership in property accessors"): what the `this` of the running getters took over (a `return` of it goes to the caller after
 * all), and the argument list in which a property assignment of an accessor hands a value to the setter it calls (the setter takes it on entry). */
typedef struct AccEntry { Owned* o; uint32_t slot; FireGen gen; } AccEntry;
typedef struct AccState { AccEntry* items; uint32_t top, cap; OwnList* handOff; } AccState;
/* A record that is being constructed (its writes are allowed): the chain of `new` on the running task (step 9). */
typedef struct RecInit { struct Obj* o; struct RecInit* next; } RecInit;
#ifdef __cplusplus
#define FIRE_ZERO_INIT {}
#else
#define FIRE_ZERO_INIT {0}
#endif
/* The debugger (fire_debug.h): the top of the shadow stack of this thread, the depth of the code the VM would run nested, the thread for the debugger. */
typedef struct DbgFrame DbgFrame;
typedef struct DbgThread DbgThread;
/* Stack traces of the native build (docs/spec/STACKTRACE.md section 13): the frame a fire function keeps on the chain of its strand (see FireTFrame). */
typedef struct FireTFrame FireTFrame;
typedef struct FireFnInfo FireFnInfo;
#ifdef FIRE_DEBUG
extern FIRE_RT_DATA volatile int g_dbgArmed;     /* a debugger is attached */
extern FIRE_RT_DATA volatile int g_dbgThrown;    /* it stops at a caught `throw` too */
#define FIRE_DEBUG_THREAD_VARS(X) \
    X(DbgFrame*, g_dbgTop, NULL) \
    X(int32_t, g_dbgNest, 0) \
    X(DbgThread*, g_dbgSelf, NULL)
#else
#define FIRE_DEBUG_THREAD_VARS(X)
#endif
/* Without the GIL: the free slots of the slot table this thread keeps (see FIRE_SLOT_SEGMENTS). */
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
#define FIRE_SLOT_CACHE 64u
typedef struct SlotCache { uint32_t n; uint32_t slot[FIRE_SLOT_CACHE]; } SlotCache;
#define FIRE_SLOT_THREAD_VARS(X) X(SlotCache, g_slotCache, FIRE_ZERO_INIT) \
    X(uint8_t, g_domReader, 0)   /* 1: a fire thread that does not hold the read side of the globals' lock (see DomLock): its next touch of the shared domain \
                                  * takes it. 2: a fire thread that holds it (or the write side, in a section). 0: the main program - one test of this \
                                  * byte tells it from a thread that takes what it reads (FIRE_DOM_TAKE) */ \
    X(uint8_t, g_domHeld, 0)     /* ... it holds it (until its next safe point) */ \
    X(fire_mutex*, g_pkgHeld, NULL)   /* the lock of the package whose native runs on this thread (see FIRE_PKG_ENTER) */ \
    X(uint8_t, g_natDom, 0)      /* a fire thread in a native that got something of the shared domain: it keeps the read side for it (fire_natBegin) */ \
    X(struct ThreadRec*, g_self, NULL)  /* this fire thread as an owner of originals that other threads `sync` into (see ThreadRec) */ \
    X(struct LentReader*, g_lentRd, NULL)  /* this strand reads records lent to it (see the lent records): its epoch */
#else
#define FIRE_SLOT_THREAD_VARS(X)
#endif
#define FIRE_THREAD_VARS(X) \
    FIRE_DEBUG_THREAD_VARS(X) \
    FIRE_SLOT_THREAD_VARS(X) \
    X(uintptr_t, g_stackLimit, 0)       /* the guards (FIRE_STACK_LOW): a call whose stack pointer is below this address trips them - the reserve of the stack \
                                         * begins there (0: no check on this strand; UINTPTR_MAX: a guard is pending, the next call or safe point trips it) */ \
    X(uintptr_t, g_stackSoft, 0)        /* ... where the StackOverflowException is thrown (g_stackLimit while none is being handled) */ \
    X(uintptr_t, g_stackHard, 0)        /* ... while one is being handled: the last part of the reserve, for the catch block - below it the program ends */ \
    X(uint8_t, g_guard, 0)              /* the guards of this strand (FIRE_GUARD_*): a stack overflow is being handled, an OutOfMemoryException is pending */ \
    X(UnwindState, g_unwind, FIRE_ZERO_INIT) \
    X(Pool, g_pool, FIRE_ZERO_INIT) \
    X(Handler*, g_handlers, NULL) \
    X(OwnList*, g_globalOwn, NULL)   /* the global scope: thrown exceptions belong to it (SPEC 7.6) */ \
    X(Pending*, g_pending, NULL) \
    X(uint64_t, g_throwToken, 0) \
    X(uint8_t, g_isThread, 0)           /* 1 on a fire thread */ \
    X(uint8_t, g_isFire, 0)             /* 1 on a thread of `fire` (one the main program waits for at its end: g_threadsLive) */ \
    X(int32_t, g_jobDepth, 0)           /* a `fire global` job is running on this thread */ \
    X(int32_t, g_noSyncDepth, 0)        /* something runs for itself (a destructor, a host service, `catch threads`/`catch terminate`): no automatic queue in it */ \
    X(uint32_t, g_attnMask, 7u)         /* the signals this thread looks at (ATTN_ALL|ATTN_MAIN|ATTN_SECT); fire threads clear all but ATTN_ALL */ \
    X(int32_t, g_tick, 4096) \
    X(uint8_t, g_leaving, 0)            /* unwinding because of leave/terminate (or an unhandled exception): no more signals */ \
    X(uint8_t, g_failExit, 0)           /* the program ends with exit code 1: an exception that nothing caught is unwinding the stack and the globals are destroyed after it (fire_failEnd) */ \
    X(uint8_t, g_halting, 0)            /* the main program has ended and destroys its globals (the generated end of the program) */ \
    X(OwnList*, g_travel, NULL) \
    X(int32_t, g_dedicated, 0)          /* `await dedicated`: how deep (fire_dedicateEnter) */ \
    X(uint8_t, g_dedMoved, 0)           /* ... the task went to a system thread of its own for it */ \
    X(uint8_t, g_homeOff, 0)            /* a task that ran on the main program's thread went to a thread of its own for a wait in a native (gilRelease) */ \
    X(Handler*, g_dedHandlers, NULL)    /* ... the handlers when it went: a catch among them takes it back to the pool (fire_dedicateCaught) */ \
    X(struct CancelNode*, g_token, NULL)     /* the token of this task (`fire until x`); NULL: none */ \
    X(struct TokFrame*, g_tokTop, NULL)      /* the frames of `await ... until x` (innermost first) */ \
    X(struct CancelNode*, g_fireToken, NULL) /* `fire ... until x`: the node the next thread follows */ \
    X(struct ValueQueue*, g_exitExc, NULL)    /* the exceptions that end this fire thread: they wait (owned by nobody) until the thread has ended, then go to the main program (threadEntry) */ \
    X(struct ValueQueue*, g_jobExc, NULL)     /* the exceptions that end the job that runs here: they go to the main program when the job's scopes are gone (runJob) */ \
    X(Value, g_awaitReplyTo, FIRE_ZERO_INIT)  /* `await a.M()`: the actor whose next message (the call right after) gets a way back (with its generation: never a later object) */ \
    X(SectionReq*, g_curSection, NULL) \
    X(int32_t, g_secDepth, 0) \
    X(OwnList* const*, g_scopeLists, NULL)   /* a call of an ownership method with a `Takes` mode through the dispatcher: the scopes of the call (see ownMethodT) */ \
    X(int32_t, g_scopeCount, 0) \
    X(OwnList*, g_argIn, NULL)          /* `try x.Take...`: the argument list of the call that is starting - set right before the call, taken by the callee on entry (MYARGS) */ \
    X(const void*, g_pendingTake, NULL) /* rule 10: what the last `x = take v` / `obj.f = take v` / claim of a global took - its store into the main program's globals moves it there */ \
    X(uint32_t, g_reflCaller, 0xFFFFFFFFu)   /* the class of the code that called into the reflection library */ \
    X(const void*, g_callTArgs, NULL)       /* the type arguments for the next call of a generic method (TArgs) */ \
    X(int32_t, g_explicitTArgs, 0)           /* the call names its type arguments (`M<string>(x)`): their number - only generic overloads with that many count */ \
    X(Zombies, g_zombies, FIRE_ZERO_INIT)          /* destroyed objects whose memory is freed at the end of the batch */ \
    X(BridgeError, g_ioError, FIRE_ZERO_INIT)      /* the IO bridge: the last error of this thread */ \
    X(BridgeError, g_deviceError, FIRE_ZERO_INIT)  /* the device bridge */ \
    X(BridgeError, g_gfxError, FIRE_ZERO_INIT)     /* the graphics bridge: the message of the last failed image function */ \
    X(AccState, g_acc, FIRE_ZERO_INIT)             /* property accessors: what their `this` took over, the hand-over to a setter */ \
    X(RecInit*, g_recInit, NULL)                   /* the records that are being constructed (step 9) */ \
    X(FireTFrame*, g_traceTop, NULL)               /* stack traces: the innermost frame of a fire function on this strand (NULL: none, or `#stacktrace off`) */ \
    X(char*, g_traceTrailer, NULL)                 /* ... a fire thread: the line that ends its traces (`in thread 'Fire #1', started at main.fire:40`) */ \
    X(const char*, g_traceStartAt, NULL)           /* ... where the `fire` that starts a thread right now stands (set right before fireThread) */ \
    X(const FireFnInfo*, g_traceNat, NULL)         /* ... the native of a package or a bridge that runs right now (its callbacks: `at __GRPHWinTick (native)`) */

#if defined(FIRE_THREADS) && (defined(FIRE_TLS_STRUCT) || defined(FIRE_DLL) || defined(FIRE_TASK_STATE))
typedef struct ThreadLocals {
#define FIRE_X(type, name, init) type name;
    FIRE_THREAD_VARS(FIRE_X)
#undef FIRE_X
} ThreadLocals;
#if defined(FIRE_DLL) && !defined(FIRE_TASK_STATE)
/* Linkage "shared" on Windows with the GIL (or with TinyCC): a DLL cannot hand out its thread-local variables (__declspec(thread) cannot be imported) - the runtime DLL keeps them in one block per
 * thread, the program and the modules ask it for the block of the calling thread (the same block for the whole life of a thread: FIRE_CONST_FN lets the compiler
 * ask once per function). */
#ifdef FIRE_DLL_RUNTIME
#define FIRE_XI(type, name, init) init,
static FIRE_TLS ThreadLocals fire_tlsBlock = { FIRE_THREAD_VARS(FIRE_XI) };
#undef FIRE_XI
#define FIRE_TLV(name) (fire_tlsBlock.name)
#else
#define FIRE_TLV(name) (fire_tl()->name)
#endif
FIRE_RT_FN ThreadLocals* fire_tl(void) FIRE_CONST_FN;
#elif defined(FIRE_TASK_STATE)
/* The structure of the running task: the worker's pointer to it - read without a test (a test on every access cost 12 % in a benchmark of four threads,
 * without it the structure is as fast as thread-local variables). So every strand gets its structure before it runs fire code: the main program in
 * fire_threadsInit, a fire thread in threadEntry; a thread of a package that calls into the runtime (strings, exceptions, fire code) calls
 * fire_strandAttach() first and fire_strandDetach() at its end. */
#ifdef FIRE_TLS_EMULATED
#define fire_curTask (*(ThreadLocals**)&FIRE_TLS_SLOT(0))   /* (TinyCC: a slot on a key of the platform - fire_platform_posix.h) */
#else
extern FIRE_TLS ThreadLocals* fire_curTask;
#endif
FIRE_COLD FIRE_FN ThreadLocals* fire_tlNew(void) {
#define FIRE_XI(type, name, init) init,
    static const ThreadLocals init = { FIRE_THREAD_VARS(FIRE_XI) };
#undef FIRE_XI
    ThreadLocals* t = (ThreadLocals*)malloc(sizeof(ThreadLocals));
    if (!t) { fputs("fire runtime error: Out of memory.\n", stderr); abort(); }
    *t = init;
    fire_curTask = t;
    return t;
}
/* (read through a function that is never inlined: a compiler may keep the address of a thread-local variable across a call - after a switch of tasks that
 * is the slot of the old worker. The function reads the slot of the worker it runs on; marked const, its result - the task, which stays the same across a
 * switch - is asked for once per function.) */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline, const)) static ThreadLocals* fire_tlGet(void) { return fire_curTask; }
#elif defined(_MSC_VER)
__declspec(noinline) static ThreadLocals* fire_tlGet(void) { return fire_curTask; }
#else
static ThreadLocals* fire_tlGet(void) { return fire_curTask; }
#endif
#define fire_tl() (fire_tlGet())
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static void fire_strandAttach(void) { if (!fire_curTask) fire_tlNew(); }
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static void fire_strandDetach(void) { free(fire_curTask); fire_curTask = NULL; }   /* (never inlined either: called after the task's switches) */
#define FIRE_TLV(name) (fire_tl()->name)
#else
/* The structure of the calling task (made when the task first asks). */
FIRE_FN ThreadLocals* fire_tl(void) {
    void* p = fire_tls_get();
    if (FIRE_UNLIKELY(!p)) {
        ThreadLocals* t = (ThreadLocals*)calloc(1, sizeof(ThreadLocals));
        if (!t) { fputs("fire runtime error: Out of memory.\n", stderr); abort(); }
        t->g_attnMask = 7u;
        t->g_tick = 4096;
        t->g_reflCaller = 0xFFFFFFFFu;
        fire_tls_set(t);
        p = t;
    }
    return (ThreadLocals*)p;
}
#define FIRE_TLV(name) (fire_tl()->name)
#endif
#define g_unwind FIRE_TLV(g_unwind)
#define g_pool FIRE_TLV(g_pool)
#define g_handlers FIRE_TLV(g_handlers)
#define g_globalOwn FIRE_TLV(g_globalOwn)
#define g_pending FIRE_TLV(g_pending)
#define g_throwToken FIRE_TLV(g_throwToken)
#define g_isThread FIRE_TLV(g_isThread)
#define g_jobDepth FIRE_TLV(g_jobDepth)
#define g_noSyncDepth FIRE_TLV(g_noSyncDepth)
#define g_attnMask FIRE_TLV(g_attnMask)
#define g_tick FIRE_TLV(g_tick)
#define g_leaving FIRE_TLV(g_leaving)
#define g_failExit FIRE_TLV(g_failExit)
#define g_halting FIRE_TLV(g_halting)
#define g_isFire FIRE_TLV(g_isFire)
#define g_travel FIRE_TLV(g_travel)
#define g_exitExc FIRE_TLV(g_exitExc)
#define g_jobExc FIRE_TLV(g_jobExc)
#define g_awaitReplyTo FIRE_TLV(g_awaitReplyTo)
#define g_token FIRE_TLV(g_token)
#define g_tokTop FIRE_TLV(g_tokTop)
#define g_fireToken FIRE_TLV(g_fireToken)
#define g_dedicated FIRE_TLV(g_dedicated)
#define g_dedMoved FIRE_TLV(g_dedMoved)
#define g_dedHandlers FIRE_TLV(g_dedHandlers)
#define g_homeOff FIRE_TLV(g_homeOff)
#define g_curSection FIRE_TLV(g_curSection)
#define g_secDepth FIRE_TLV(g_secDepth)
#define g_argIn FIRE_TLV(g_argIn)
#define g_pendingTake FIRE_TLV(g_pendingTake)
#define g_scopeLists FIRE_TLV(g_scopeLists)
#define g_scopeCount FIRE_TLV(g_scopeCount)
#define g_reflCaller FIRE_TLV(g_reflCaller)
#define g_callTArgs FIRE_TLV(g_callTArgs)
#define g_explicitTArgs FIRE_TLV(g_explicitTArgs)
#define g_zombies FIRE_TLV(g_zombies)
#define g_ioError FIRE_TLV(g_ioError)
#define g_deviceError FIRE_TLV(g_deviceError)
#define g_gfxError FIRE_TLV(g_gfxError)
#define g_acc FIRE_TLV(g_acc)
#define g_recInit FIRE_TLV(g_recInit)
#define g_traceTop FIRE_TLV(g_traceTop)
#define g_traceTrailer FIRE_TLV(g_traceTrailer)
#define g_traceStartAt FIRE_TLV(g_traceStartAt)
#define g_traceNat FIRE_TLV(g_traceNat)
#define g_stackLimit FIRE_TLV(g_stackLimit)
#define g_stackSoft FIRE_TLV(g_stackSoft)
#define g_stackHard FIRE_TLV(g_stackHard)
#define g_guard FIRE_TLV(g_guard)
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
#define g_slotCache FIRE_TLV(g_slotCache)
#define g_domReader FIRE_TLV(g_domReader)
#define g_domHeld FIRE_TLV(g_domHeld)
#define g_pkgHeld FIRE_TLV(g_pkgHeld)
#define g_natDom FIRE_TLV(g_natDom)
#define g_self FIRE_TLV(g_self)
#define g_lentRd FIRE_TLV(g_lentRd)
#endif
#ifdef FIRE_DEBUG
#define g_dbgTop FIRE_TLV(g_dbgTop)
#define g_dbgNest FIRE_TLV(g_dbgNest)
#define g_dbgSelf FIRE_TLV(g_dbgSelf)
#endif
#else
#define FIRE_X(type, name, init) extern FIRE_RT_DATA FIRE_TLS type FIRE_CC_NEAR_DATA name;   /* (FIRE_CC_NEAR_DATA: the 16-bit real mode keeps them in the data segment of the program - a test of g_unwind is one instruction) */
FIRE_THREAD_VARS(FIRE_X)
#undef FIRE_X
#endif

#if !(defined(FIRE_THREADS) && defined(FIRE_TASK_STATE))
#define fire_strandAttach() ((void)0)   /* (a thread of a package that calls into the runtime: nothing to do here - see FIRE_TASK_STATE) */
#define fire_strandDetach() ((void)0)
#endif

/* ---------------------------------------------------------------------------------------------------------------------
 * The guards (docs/spec/STACKTRACE.md section 14, VM_C.md "Die Wächter"): what would end the process becomes an exception where the program can still go on,
 * and a crash that cannot be turned into one is reported with the fire stack trace and a fixed exit code.
 *  * StackOverflowException: every fire function compares the stack pointer with g_stackLimit at its entry (FIRE_STACK_LOW, generated) - the limit is a
 *    margin above the low end of the strand's stack (the system thread's, a task's coroutine). The first time it is passed, the exception is thrown and the
 *    limit goes down to g_stackHard: the catch block runs on top of the deep stack and has the margin between them. When a catch block ends the limit is the
 *    soft one again; passing the hard one while a stack overflow is being handled ends the program (fire_crash). The VM in C counts its frames as well.
 *  * OutOfMemoryException: a block of memory (FIRE_OOM_RESERVE) is held from the start. An allocation of the runtime that fails gives it back and tries again;
 *    if that works, the exception is pending on the strand (g_guard) and thrown at its next safe point - the entry of a fire function, a loop's jump back
 *    with threads, the VM's calls and jumps back - where the runtime is in a state it can unwind from. The block is taken again when a catch block ends.
 *    An allocation too large to ever succeed (an array of a billion elements) throws at once where the program asks for it.
 *  * The crash handler (fire_guardInit): SIGSEGV, SIGBUS, SIGFPE, SIGILL on POSIX (on a stack of its own, sigaltstack), a vectored exception handler on
 *    Windows. It writes `Fatal error: <what>` and the fire stack trace as far as it can be read (else the raw return addresses) to stderr and ends the
 *    process with FIRE_CRASH_EXIT.
 * Only where the platform has what it takes (Linux, macOS, the BSDs, Windows; gcc, clang, MSVC, TinyCC); FIRE_NO_GUARDS leaves them out. */
#define FIRE_CRASH_EXIT 70   /* the exit code of a crash (EX_SOFTWARE of sysexits.h) - spark reports it as one */
enum { FIRE_GUARD_SO = 1, FIRE_GUARD_OOM = 2, FIRE_GUARD_FRAMES = 4, FIRE_GUARD_RESERVE = 8 };
#if !defined(FIRE_NO_GUARDS) && !defined(FIRE_LIBRARY) && !defined(__cplusplus) && !defined(__EMSCRIPTEN__) && !defined(FIRE_GREEN_THREADS) \
    && !defined(FIRE_TLS_STRUCT) && (defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__) || defined(_WIN32)) \
    && (defined(__GNUC__) || defined(__clang__) || defined(_MSC_VER) || defined(__TINYC__))
#define FIRE_GUARDS 1
#endif
#ifdef FIRE_GUARDS
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#define FIRE_SP() ((uintptr_t)_AddressOfReturnAddress())
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__) || defined(__aarch64__))
/* (the stack pointer itself: __builtin_frame_address(0) would make every function set up a frame pointer - fib(38) 50 % slower) */
static inline uintptr_t fire_spNow(void) {
    uintptr_t sp;
#if defined(__x86_64__)
    __asm__("movq %%rsp, %0" : "=r"(sp));
#elif defined(__i386__)
    __asm__("movl %%esp, %0" : "=r"(sp));
#else
    __asm__("mov %0, sp" : "=r"(sp));
#endif
    return sp;
}
#define FIRE_SP() fire_spNow()
#if defined(FIRE_UNOPT_MACROS) && defined(__GNUC__) && defined(__x86_64__)
#undef FIRE_SP
#define FIRE_SP() ({ uintptr_t sp_; __asm__("movq %%rsp, %0" : "=r"(sp_)); sp_; })   /* (the entry of every function: not a call) */
#endif
#else
#define FIRE_SP() ((uintptr_t)__builtin_frame_address(0))
#endif
/* (generated at the entry of every fire function: true when its stack is in the reserve or a guard is pending - then it calls fire_guardTrip and returns) */
#define FIRE_STACK_LOW() FIRE_UNLIKELY(FIRE_SP() < g_stackLimit)
#ifndef FIRE_OOM_RESERVE
#define FIRE_OOM_RESERVE (1024u * 1024u)
#endif
FIRE_COLD FIRE_RT_FN void* fire_mallocSlow(size_t n);
FIRE_COLD FIRE_RT_FN void* fire_callocSlow(size_t count, size_t size);
FIRE_COLD FIRE_RT_FN void* fire_reallocSlow(void* p, size_t n);
/* The allocations of the runtime: on failure the reserve is given back and the allocation tried again (see above). */
FIRE_FN void* fire_malloc(size_t n) { void* p = malloc(n); return FIRE_LIKELY(p != NULL) ? p : fire_mallocSlow(n); }
FIRE_FN void* fire_calloc(size_t count, size_t size) { void* p = calloc(count, size); return FIRE_LIKELY(p != NULL) ? p : fire_callocSlow(count, size); }
FIRE_FN void* fire_realloc(void* q, size_t n) { void* p = realloc(q, n); return FIRE_LIKELY(p != NULL) ? p : fire_reallocSlow(q, n); }
#else
#define FIRE_SP() ((uintptr_t)0)
#define FIRE_STACK_LOW() 0
#define fire_malloc malloc
#define fire_calloc calloc
#define fire_realloc realloc
#endif
/* The guards of the calling strand: the bounds of its stack (`low`, `size` bytes above it - NULL: those of the system thread it runs on). */
FIRE_RT_FN void fire_stackGuardSet(const void* low, size_t size);
FIRE_RT_FN void fire_stackGuardEnd(void);   /* (the end of a system thread of its own: the stack of its crash handler goes - 64 KB that every thread of `fire dedicated`, in the VM every `fire`, leaked) */
/* At the start of the program (the generated fire_init, the VM's main): the stack of the main thread, the reserve, the crash handler. */
FIRE_RT_FN void fire_guardInit(void);
/* A guard tripped (FIRE_STACK_LOW at a function's entry, a safe point): throws the pending OutOfMemoryException or the StackOverflowException (the result
 * of the throw: what a `resume` gave, else undefined with the unwinding started), or ends the program at the hard limit. */
FIRE_RT_FN Value fire_guardTrip(void);
/* (the entry of a generated function: the guard above - `r` its result then; a function returning nothing gives no `r`) */
#define FIRE_STACK_GUARD(r) do { if (FIRE_STACK_LOW()) { fire_guardTrip(); return r; } } while (0)
/* A catch block ended (throwValueR): the stack limit is the soft one again, the reserve is taken again. */
FIRE_RT_FN void fire_guardCaught(void);
/* The end of the program after a crash the runtime noticed itself (the hard limit of the stack, memory that is gone with the reserve): `Fatal error: what`,
 * the fire stack trace, FIRE_CRASH_EXIT. */
FIRE_NORETURN FIRE_RT_FN void fire_crash(const char* what);
/* The crash report of a program with a window (docs/spec/STACKTRACE.md section 15): it has no console, so the end of an unhandled exception or a crash also
 * shows a message that lets the user save the report (`crash-<date>_<time>.txt`). fire_crashWindowed: generated into fire_init of a `#noconsole` program
 * (`name`: its #name, NULL: the file's; `about`: "native, target linux, version 1.2.0.0"), and on Windows taken from the subsystem of the executable itself
 * (the C VM bundled with a program). FIRE_CRASH_DIALOG=0 turns it off, `save` writes the file without asking (FIRE_CRASH_DIR: the folder to try first).
 * fire_crashOffer: the report is on stderr - `first` (its first line, or the whole text) and `rest` (the trace, NULL: none) go to the message and the file. */
FIRE_RT_FN void fire_crashWindowed(const char* name, const char* about);
FIRE_RT_FN void fire_crashOffer(const char* first, const char* rest);
/* The OutOfMemoryException where the program asked for a block that cannot be had (an array, a buffer, a string of that size): thrown, the result is that
 * of the throw. */
FIRE_RT_FN Value fire_oomThrow(void);

/* A run-time error that the language reports as an exception (see the exceptions section): the exception is thrown, or - when the program has no exceptions
 * at all - it ends the program. */
FIRE_FN Value indexError(const char* what, int64_t index, int64_t length);
/* The use of a destroyed object, array or buffer (SPEC 2.3, 2.5): a DestroyedException, or the end of the program when there are no exceptions. */
FIRE_FN Value destroyedError(Value leaf);
/* An integer division or modulo by zero: a DivideByZeroException, or the end of the program when there are no exceptions. */
FIRE_FN Value divideByZero(void);

#if defined(FIRE_LIBRARY) && defined(__cplusplus)
FIRE_END
/* The natives of a package built as a shared library for the virtual machine (native/abi/fire_pkg_wrapper.hpp): a run-time error does not end the process, it is
 * thrown (a C++ exception) to the wrapper of the entry point, which reports it to the VM. */
namespace fire {
struct FireFatalError { char text[256]; };
/* An exception of the program that a native of the package throws (`fireError("TimeException", "text")`): the wrapper of the entry point reports the class and
 * the text to the VM, which throws the exception there. */
struct FireClassError { char cls[96]; char text[256]; };
/* What the host of the VM decides (fire_pkg_abi.h: `fire_host`); null until the host has told the library. */
inline const fire_host*& libraryHost() { static const fire_host* host = nullptr; return host; }
}
FIRE_BEGIN
FIRE_NORETURN FIRE_FN void fatal(const char* message) {
    FireFatalError e;
    snprintf(e.text, sizeof e.text, "%s", message);
    throw e;
}
FIRE_NORETURN FIRE_FN void unsupported(const char* what) {
    FireFatalError e;
    snprintf(e.text, sizeof e.text, "'%s' is not supported in a package library", what);
    throw e;
}
FIRE_NORETURN FIRE_FN Value fireError(const char* cls, const char* utf8) {
    FireClassError e;
    snprintf(e.cls, sizeof e.cls, "%s", cls);
    snprintf(e.text, sizeof e.text, "%s", utf8);
    throw e;
}
/* (in a package library an exception of the language goes to the VM, which throws it there) */
FIRE_NORETURN FIRE_FN void fatalException(const char* cls, const char* message) { fireError(cls, message); }
#elif defined(FIRE_LIBRARY)
/* The natives of a package in C built as a shared library for the virtual machine (native/abi/fire_pkg_wrapper.h): a run-time error does not end the process - it
 * jumps back (longjmp) to the wrapper of the entry point, which reports it to the VM. (So a native that calls fireError or fatal must not hold anything it has to
 * release first: memory it allocated with malloc, a lock.) The calls into the library are serialised: one jump target is enough. */
#include <setjmp.h>
typedef struct FireLibraryError { int kind; char cls[96]; char text[256]; } FireLibraryError;   /* kind 1: an error of the runtime, 2: an exception of the program */
extern jmp_buf* g_libraryJump;
extern FireLibraryError g_libraryError;
/* What the host of the VM decides (fire_pkg_abi.h: `fire_host`); null until the host has told the library. */
extern const fire_host* g_libraryHost;
FIRE_FN const fire_host* libraryHost(void) { return g_libraryHost; }
FIRE_NORETURN FIRE_FN void fireLibraryJump(int kind, const char* cls, const char* text) {
    g_libraryError.kind = kind;
    snprintf(g_libraryError.cls, sizeof g_libraryError.cls, "%s", cls);
    snprintf(g_libraryError.text, sizeof g_libraryError.text, "%s", text);
    if (g_libraryJump == NULL) { fprintf(stderr, "fire package library: %s\n", text); abort(); }
    longjmp(*g_libraryJump, 1);
}
FIRE_NORETURN FIRE_FN void fatal(const char* message) { fireLibraryJump(1, "", message); }
FIRE_NORETURN FIRE_FN void unsupported(const char* what) {
    char text[256];
    snprintf(text, sizeof text, "'%s' is not supported in a package library", what);
    fireLibraryJump(1, "", text);
}
FIRE_NORETURN FIRE_FN Value fireError(const char* cls, const char* utf8) { fireLibraryJump(2, cls, utf8); }
/* (in a package library an exception of the language goes to the VM, which throws it there) */
FIRE_NORETURN FIRE_FN void fatalException(const char* cls, const char* message) { fireLibraryJump(2, cls, message); }
#ifndef FIRE_THREADS
/* The services of the runtime for a package with a thread of its own (the windows' managers), in a library for the VM: what the main program of a native build does
 * at its safe points, the VM does - the library asks it (fire_host.request_service), and it calls fire_pkg_service of the library back on its thread. The holds on the
 * end of the program are the VM's (fire_host.hold). The GIL of a native build is the lock of the library's calls (fire_pkg_wrapper.h): a native that waits lets go of it. */
typedef void (*HostService)(void);
extern HostService g_hostServices[8];
extern uint32_t g_hostServiceCount;
extern fire_atomic32 g_hostPending;
#define FIRE_HOST_HAS(field) (g_libraryHost != NULL && (size_t)g_libraryHost->size >= offsetof(fire_host, field) + sizeof g_libraryHost->field && g_libraryHost->field != NULL)
FIRE_FN void hostAddService(HostService service) { if (g_hostServiceCount < 8) g_hostServices[g_hostServiceCount++] = service; }
FIRE_FN void hostRequest(void) {
    fire_atomic_store(&g_hostPending, 1);
    if (FIRE_HOST_HAS(request_service)) g_libraryHost->request_service();
}
FIRE_FN void hostHold(int32_t delta) { if (FIRE_HOST_HAS(hold)) g_libraryHost->hold(delta); }
/* (fire_pkg_service: the library's services, if one was asked for) */
FIRE_FN void hostServe(void) {
    uint32_t i;
    if (fire_atomic_exchange(&g_hostPending, 0) == 0) return;
    for (i = 0; i < g_hostServiceCount; i++) g_hostServices[i]();
}
void fire_pkgLock(void);
void fire_pkgUnlock(void);
FIRE_FN void gilAcquire(void) { fire_pkgLock(); }
FIRE_FN void gilRelease(void) { fire_pkgUnlock(); }
#endif
#else
FIRE_NORETURN FIRE_COLD FIRE_FN void fatal(const char* message) {
#ifdef FIRE_VM
    fire_vmNoteError(message);
#endif
    char first[600];
    fflush(stdout);
    snprintf(first, sizeof first, "fire runtime error: %s", message);
    fprintf(stderr, "%s\n", first);
    fflush(stderr);
    fire_crashOffer(first, NULL);   /* (a program with a window: the message, docs/spec/STACKTRACE.md section 15) */
    exitNow(1);
}

FIRE_FN void fire_tracePrintHere(void);
FIRE_FN char* fire_traceTextHere(void);
/* An exception of the language that nothing catches (a program without exceptions ends at the first one): the text and the exit code of the VM's command line
 * runner (UncaughtScriptException: "Unhandled exception of type 'Class': message", exit code 1). */
FIRE_NORETURN FIRE_COLD FIRE_FN void fatalException(const char* cls, const char* message) {
    char first[1200];
    char* trace;
    fflush(stdout);
    snprintf(first, sizeof first, "Unhandled exception of type '%s': %s", cls, message);
    fprintf(stderr, "%s\n", first);
    trace = fire_traceTextHere();   /* (the stack trace of the place where it ends, docs/spec/STACKTRACE.md) */
    if (trace) fputs(trace, stderr);
    fflush(stderr);
    fire_crashOffer(first, trace);
    free(trace);
    exitNow(1);
}

FIRE_NORETURN FIRE_COLD FIRE_FN void unsupported(const char* what) {
    char first[600];
    fflush(stdout);
    snprintf(first, sizeof first, "fire runtime error: '%s' is not supported by the native backend yet", what);
    fprintf(stderr, "%s\n", first);
    fflush(stderr);
    fire_crashOffer(first, NULL);
    exitNow(1);
}
/* An exception of the program that a native of a package throws (`fireError("TimeException", "text")`): thrown, or - when the program has no exceptions - the
 * end of the program (defined with the exceptions below). */
FIRE_FN Value fireError(const char* cls, const char* utf8);
#endif

FIRE_FN bool isNumeric(Value v) { return v.kind == K_Int || v.kind == K_Float; }
FIRE_FN Real toR(Value v) { return v.kind == K_Float ? v.f : (Real)v.i; }
/* The int of a Value for a typed native in C (docs/packages/README.md "Typed functions"): lenient like the natives read their Values - a float gives its whole part. */
FIRE_FN int64_t fire_natI(Value v) { return v.kind == K_Float ? (int64_t)v.f : (int64_t)v.i; }
/* (the same without a copy of the Value, for the generated code: `v` is a variable) */
#define FIRE_NATI(v) ((v).kind == K_Float ? (int64_t)(v).f : (int64_t)(v).i)
#define FIRE_NATR(v) ((v).kind == K_Float ? (v).f : (Real)(v).i)

/* The fewest digits (`%.*e`) that read back as the same number: `digits` is d.ddde+XX. `single`: the number is a float32. */
/* (the precision is at most 16; where gcc inlines this into a small caller - a unit of a split program - it does not see that and warns about truncation) */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif
FIRE_FN void fire_shortestE(double v, bool single, char* sci, size_t cap) {
    int lo = 0, hi = single ? 8 : 16;
    /* (more digits never read back worse: the smallest precision that works is found by bisection) */
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        snprintf(sci, cap, "%.*e", mid, v);
        /* (stored through volatile: a compiler that keeps the x87 registers - Open Watcom - would compare with more bits than a float or a double has) */
        volatile double back = strtod(sci, NULL);
        volatile float backF = (float)back, vF = (float)v;
        if (single ? backF == vF : back == v) hi = mid; else lo = mid + 1;
    }
    snprintf(sci, cap, "%.*e", lo, v);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

/* Real -> text like .NET Core 3.0+ `double.ToString()` / `float.ToString()`: shortest round-trip digits, positional notation for 1E-4 <= |x| < 1E17 (double)
 * or 1E9 (float), otherwise `d.dddE+XX`. */
FIRE_FN int formatFloating(double v, bool single, char* out) {
    char sci[40];
    char digits[24] = {0};
    int nd = 0, n = 0, exp10;
    bool negative = false;
    const char* c = sci;
    if (isnan(v)) { memcpy(out, "NaN", 3); return 3; }
    if (isinf(v)) { if (v < 0) { memcpy(out, "-Infinity", 9); return 9; } memcpy(out, "Infinity", 8); return 8; }
    if (v == 0) { if (signbit(v)) { out[0] = '-'; out[1] = '0'; return 2; } out[0] = '0'; return 1; }
    fire_shortestE(v, single, sci, sizeof sci);
    /* sci = [-]d[.ddd]e[+-]XX */
    if (*c == '-') { negative = true; c++; }
    for (; *c && *c != 'e'; c++) if (*c != '.') digits[nd++] = *c;
    exp10 = atoi(c + 1);
    if (negative) out[n++] = '-';
    if (exp10 >= (single ? 9 : 17) || exp10 < -4) {
        int e = exp10 < 0 ? -exp10 : exp10;
        out[n++] = digits[0];
        if (nd > 1) { int k; out[n++] = '.'; for (k = 1; k < nd; k++) out[n++] = digits[k]; }
        out[n++] = 'E'; out[n++] = exp10 < 0 ? '-' : '+';
        if (e < 10) out[n++] = '0';
        n += snprintf(out + n, 8, "%d", e);
        return n;
    }
    if (exp10 >= 0) {
        int k;
        for (k = 0; k <= exp10; k++) out[n++] = k < nd ? digits[k] : '0';
        if (nd > exp10 + 1) { out[n++] = '.'; for (k = exp10 + 1; k < nd; k++) out[n++] = digits[k]; }
    } else {
        int k;
        out[n++] = '0'; out[n++] = '.';
        for (k = 0; k < -exp10 - 1; k++) out[n++] = '0';
        for (k = 0; k < nd; k++) out[n++] = digits[k];
    }
    return n;
}
FIRE_FN int formatReal(Real v, char* out) { return formatFloating((double)v, sizeof(Real) == 4, out); }

/* ---------------------------------------------------------------------------------------------------------------------
 * Units (SPEC 3): a unit is a vector of exponents over the base symbols of the program (`g_dimNames`: m, s, apples, ...) and a scale factor to the base.
 * `Value.unit` is the index into a table that grows at run time - `mm * mm` or `m / s` make new entries - and is interned (same dimensions, scale and display
 * text = same index). Two indices can still mean equal units (`unitEq`).
 * --------------------------------------------------------------------------------------------------------------------- */
#ifndef FIRE_NDIMS
#define FIRE_NDIMS 1
#endif
/* The base symbols, in the order of the dimension vectors (sorted like the VM prints them). Defined by the generated code; with linkage "shared" a fire plugin
 * puts the dimensions of its units the program does not have into its free (empty) places - then g_dimsAdded is set and the names are printed in their order
 * (unitDimOrder), not in that of the places. */
FIRE_HOST_EXTERN const char* g_dimNames[];

typedef struct UnitInit { int32_t dims[FIRE_NDIMS]; double scale; const char* display; double offset; int32_t conv; int32_t ulconv; } UnitInit;
typedef struct UnitDef {
    int32_t dims[FIRE_NDIMS];
    double scale;
    const char* display;   /* the symbol of a named unit (`mm`), null for a derived one */
    const char* name;      /* Unit.ToString() */
    double offset;         /* Unit.Offset: value_in_base = value * scale + offset (`unit Celsius: C { coerce K => value + 273.15 }`) */
    int32_t conv;          /* Unit.Converter: the index of the conversion functions of the unit (g_unitTo/g_unitFrom), -1 for none */
    int32_t ulconv;        /* Unit.UnitlessConverter: the index of the functions that make a plain number of a value of the unit (dB), -1 for none */
} UnitDef;
/* The conversion functions of the units that have them (the static methods To and From of their hidden classes, generated). */
typedef Value (*UnitConvFn)(Value);
extern FIRE_RT_DATA const UnitConvFn* g_unitTo;
extern FIRE_RT_DATA const UnitConvFn* g_unitFrom;
extern FIRE_RT_DATA UnitDef* g_ud;
extern FIRE_RT_DATA uint32_t g_udCount, g_udCap;
extern FIRE_RT_DATA bool g_dimsAdded;

FIRE_FN bool unitDimsZero(const int32_t* dims) {
    int i;
    for (i = 0; i < FIRE_NDIMS; i++) if (dims[i]) return false;
    return true;
}
/* Unit.IsUnitless: no dimensions (whatever the scale). */
FIRE_FN bool unitIsUnitless(uint32_t u) { return unitDimsZero(g_ud[u].dims); }
/* The places of the dimensions in the order of their names, as the VM sorts them (letters without case first, then lower before upper case): the order of the
 * places, unless a plugin added dimensions (g_dimsAdded). */
FIRE_FN int unitDimCompare(const char* a, const char* b) {
    const char* x = a;
    const char* y = b;
    for (; *x && *y; x++, y++) {
        int cx = (*x >= 'A' && *x <= 'Z') ? *x + 32 : (unsigned char)*x, cy = (*y >= 'A' && *y <= 'Z') ? *y + 32 : (unsigned char)*y;
        if (cx != cy) return cx - cy;
    }
    if (*x || *y) return *x ? 1 : -1;
    for (x = a, y = b; *x; x++, y++) if (*x != *y) return (*x >= 'a' && *x <= 'z') ? -1 : 1;
    return 0;
}
FIRE_FN void unitDimOrder(int* order) {
    int i, j;
    for (i = 0; i < FIRE_NDIMS; i++) order[i] = i;
    if (FIRE_LIKELY(!g_dimsAdded)) return;
    for (i = 1; i < FIRE_NDIMS; i++) {
        int x = order[i];
        for (j = i; j > 0 && unitDimCompare(g_dimNames[order[j - 1]], g_dimNames[x]) > 0; j--) order[j] = order[j - 1];
        order[j] = x;
    }
}
/* The text printed after a number: nothing for a unit without dimensions. */
FIRE_FN const char* unitSuffix(uint32_t u) { return unitIsUnitless(u) ? "" : g_ud[u].name; }

/* Memory that cannot be had any more, where the runtime cannot go on without it (and the reserve did not help - it is used up, or the strand could not
 * take the exception): a native program ends as after a crash (fire_crash); the VM ends the script (fatal). */
FIRE_NORETURN FIRE_COLD FIRE_FN void outOfMemory(void) {
#if defined(FIRE_GUARDS) && !defined(FIRE_VM)
    fire_crash("Out of memory (the reserve for the OutOfMemoryException is used up).");
#else
    fatal("Out of memory.");
#endif
}

typedef struct fire_TextBuf { char buf[384]; size_t n; } fire_TextBuf;
FIRE_FN void fire_put(fire_TextBuf* t, const char* text) { for (; *text && t->n + 1 < sizeof t->buf; text++) t->buf[t->n++] = *text; }

/* Unit.ToString(): `m/s^2`, `(m*s)`, a symbol if the unit has one, `(×scale)` when the scale is not 1. */
FIRE_FN char* unitBuildName(const int32_t* dims, double scale, const char* display) {
    fire_TextBuf t;
    char* out;
    t.n = 0;
    if (unitDimsZero(dims)) fire_put(&t, "unitless");
    else if (display) fire_put(&t, display);
    else {
        int numerators = 0, denominators = 0, i, o, order[FIRE_NDIMS];
        char tmp[16];
        unitDimOrder(order);
        for (o = 0; o < FIRE_NDIMS; o++) {
            i = order[o];
            if (dims[i] > 0) { if (numerators++) fire_put(&t, "*"); fire_put(&t, g_dimNames[i]); if (dims[i] != 1) { snprintf(tmp, sizeof tmp, "^%d", (int)dims[i]); fire_put(&t, tmp); } }
        }
        if (!numerators) fire_put(&t, "1");
        for (i = 0; i < FIRE_NDIMS; i++) if (dims[i] < 0) denominators++;
        if (denominators) {
            int k = 0;
            fire_put(&t, "/");
            if (denominators > 1) fire_put(&t, "(");
            for (o = 0; o < FIRE_NDIMS; o++)
                if (dims[i = order[o]] < 0) { if (k++) fire_put(&t, "*"); fire_put(&t, g_dimNames[i]); if (dims[i] != -1) { snprintf(tmp, sizeof tmp, "^%d", (int)-dims[i]); fire_put(&t, tmp); } }
            if (denominators > 1) fire_put(&t, ")");
        }
        if (fabs(scale - 1.0) > 1e-12) {
            char num[48];
            int len;
            fire_put(&t, "(\xC3\x97");
            len = formatFloating(scale, false, num);
            num[len] = 0;
            fire_put(&t, num);
            fire_put(&t, ")");
        }
    }
    out = (char*)fire_malloc(t.n + 1);
    if (!out) outOfMemory();
    memcpy(out, t.buf, t.n);
    out[t.n] = 0;
    return out;
}

FIRE_FN void unitsInit(const UnitInit* init, uint32_t count, const UnitConvFn* to, const UnitConvFn* from) {
    uint32_t i;
    g_unitTo = to;
    g_unitFrom = from;
    g_udCap = count + 32;
    g_ud = (UnitDef*)fire_malloc(sizeof(UnitDef) * g_udCap);
    if (!g_ud) outOfMemory();
    for (i = 0; i < count; i++) {
        memcpy(g_ud[i].dims, init[i].dims, sizeof g_ud[i].dims);
        g_ud[i].scale = init[i].scale;
        g_ud[i].display = init[i].display;
        g_ud[i].name = unitBuildName(init[i].dims, init[i].scale, init[i].display);
        g_ud[i].offset = init[i].offset;
        g_ud[i].conv = init[i].conv;
        g_ud[i].ulconv = init[i].ulconv;
    }
    g_udCount = count;
}

/* A new unit at the end of the table. */
FIRE_FN uint32_t unitAppend(const int32_t* dims, double scale, const char* display, double offset, int32_t conv, int32_t ulconv) {
    UnitDef* d;
    if (FIRE_UNLIKELY(g_udCount >= FIRE_UNIT_MAX)) fatal("Too many units.");
    if (g_udCount == g_udCap) {
        g_udCap = g_udCap ? g_udCap * 2 : 32;
        g_ud = (UnitDef*)fire_realloc(g_ud, sizeof(UnitDef) * g_udCap);
        if (!g_ud) outOfMemory();
    }
    d = &g_ud[g_udCount];
    memcpy(d->dims, dims, sizeof d->dims);
    d->scale = scale;
    d->display = display;
    d->name = unitBuildName(dims, scale, display);
    d->offset = offset;
    d->conv = conv;
    d->ulconv = ulconv;
    return g_udCount++;
}

/* The index of the unit with these dimensions, scale and display text (made when it is new). */
FIRE_FN uint32_t unitIntern(const int32_t* dims, double scale, const char* display) {
    uint32_t i;
    for (i = 0; i < g_udCount; i++) {
        const UnitDef* e = &g_ud[i];
        if (e->scale == scale && e->offset == 0 && e->conv < 0 && e->ulconv < 0 && memcmp(e->dims, dims, sizeof e->dims) == 0 && ((e->display == NULL) == (display == NULL)) && (!display || strcmp(e->display, display) == 0)) return i;
    }
    return unitAppend(dims, scale, display, 0, -1, -1);
}

FIRE_FN bool unitCompatible(uint32_t a, uint32_t b) { return a == b || memcmp(g_ud[a].dims, g_ud[b].dims, sizeof g_ud[a].dims) == 0; }
/* Unit.Equals: same dimensions and the scales differ by less than 1e-12. */
FIRE_FN bool unitEq(uint32_t a, uint32_t b) {
    return a == b || (unitCompatible(a, b) && fabs(g_ud[a].scale - g_ud[b].scale) < 1e-12 && g_ud[a].offset == g_ud[b].offset && g_ud[a].conv == g_ud[b].conv && g_ud[a].ulconv == g_ud[b].ulconv);
}
/* Value.LabelledAs: two equal units that print the same (an equal unit under another name takes that name: `1dm^3:l` is `1l`). */
FIRE_FN bool unitSameLabel(uint32_t a, uint32_t b) {
    const char* x = g_ud[a].display;
    const char* y = g_ud[b].display;
    return a == b || (g_ud[a].offset == g_ud[b].offset && (x == y || (x && y && strcmp(x, y) == 0)));
}
/* Unit.IsLinear: only a factor of its base unit (no offset, no conversion functions). */
FIRE_FN bool unitLinear(uint32_t u) { return g_ud[u].offset == 0 && g_ud[u].conv < 0; }

#ifdef FIRE_EXCEPTIONS
FIRE_FN void unitConflictThrow(uint32_t from, uint32_t to);
#endif
/* Two values of different dimensions in one operation (`1m + 1s`): the UnitMismatchException of the VM - thrown (the caller returns a value that tells the
 * generated code to look at the unwinding flag), in a package library reported to the VM, without exceptions the end of the program. */
FIRE_COLD FIRE_FN void unitConflict(uint32_t from, uint32_t to) {
#ifdef FIRE_EXCEPTIONS
    unitConflictThrow(from, to);
#elif defined(FIRE_LIBRARY)
    char text[200];
    snprintf(text, sizeof text, "Incompatible units: '%s' cannot be converted to '%s'.", g_ud[from].name, g_ud[to].name);
    fireError("UnitMismatchException", text);
#else
    char text[240];
    snprintf(text, sizeof text, "Incompatible units: '%s' cannot be converted to '%s'.", g_ud[from].name, g_ud[to].name);
    fatalException("UnitMismatchException", text);
#endif
}
/* Unit.ConversionFactorTo
 * The factor between two units without the rounding error of the scales, like the VM (Unit.NiceFactor): `0.3048 / 0.0254` is 12, not 12.000000000000002; a
 * factor that is not a few units in the last place away from a number with 12 significant digits stays as it is. */
FIRE_FN double unitNiceFactor(double factor) {
    char text[32];
    double nice;
    snprintf(text, sizeof text, "%.12g", factor);
    nice = strtod(text, NULL);
    return fabs(nice - factor) <= 8 * 2.220446049250313e-16 * fabs(factor) ? nice : factor;
}
typedef struct fire_FactorEntry { uint32_t from, to; double factor; } fire_FactorEntry;
FIRE_FN double unitFactor(uint32_t from, uint32_t to) {
    FIRE_TLS_CACHE(fire_FactorEntry, cache, 64);
    fire_FactorEntry* e;
    double factor;
    if (from == to) return 1.0;
    if (!unitCompatible(from, to)) { unitConflict(from, to); return 1.0; }
    e = &cache[(from * 31u + to) & FIRE_TLS_CACHE_MASK(64)];
    if (e->from == from && e->to == to && e->factor != 0) return e->factor;
    factor = unitNiceFactor(g_ud[from].scale / g_ud[to].scale);
    e->from = from; e->to = to; e->factor = factor;
    return factor;
}

/* unitFactor between two units the generator knows (their ids are fixed): looked up once (`cache` is a static of the generated code, 0 until then). */
FIRE_FN double unitFactorCached(double* cache, uint32_t from, uint32_t to) {
    if (FIRE_LIKELY(*cache != 0)) return *cache;
    *cache = unitFactor(from, to);
    return *cache;
}

/* The units of fire and of the program a text may name (`"5mm".ToFloat()`, see below; the names of combined units look at them too). */
typedef struct TextUnit { const char* symbol; uint32_t unit; bool prefixable; } TextUnit;
extern FIRE_RT_DATA const TextUnit* g_textUnits;
extern FIRE_RT_DATA uint32_t g_textUnitCount;

/* ---- The names of combined units (Unit.CombinedName, the same steps): a list of symbols with powers. A product or a quotient keeps the symbols of its
 * operands (`kg*m/s^2`, `km/h`, `m*mm`), the same symbol counts once (`mm^2`); parts of one unit of fire with different prefixes that cancel (`m/mm*s`)
 * give their factor to the prefix of another part when one fits (`ms^-1`). ---- */
#define FIRE_UNIT_TERMS 16
typedef struct UnitTerm { char sym[32]; int exp; } UnitTerm;
typedef struct UnitTerms { UnitTerm t[FIRE_UNIT_TERMS]; int n; } UnitTerms;

/* A byte of a unit symbol in UTF-8 (the letters; the micro sign and the Greek mu are the only bytes from 0x80 on). */
FIRE_FN bool unitSymbolByte(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80; }

/* Unit.TermsOfText: `kg*m/s^2`, `1/ms`, `m^-1` (everything after a `/` divides); false when the text is not of that form. */
FIRE_FN bool unitTermsOfText(const char* text, UnitTerms* out) {
    bool divide = false;
    size_t i = 0;
    out->n = 0;
    for (;;) {
        size_t start = i, end;
        int32_t power = 1;   /* (16-bit int: the check of its size must not overflow) */
        while (text[i] && unitSymbolByte((unsigned char)text[i])) i++;
        end = i;
        if (end == start) {
            if (divide || out->n > 0 || text[i] != '1' || text[i + 1] != '/') return false;
            i++;
        } else {
            if (end - start >= sizeof out->t[0].sym || out->n == FIRE_UNIT_TERMS) return false;
            if (text[i] == '^') {
                bool negative = false;
                size_t digits;
                i++;
                if (text[i] == '-') { negative = true; i++; }
                digits = i;
                power = 0;
                while (text[i] >= '0' && text[i] <= '9') { power = power * 10 + (text[i] - '0'); i++; if (power > 100000) return false; }
                if (i == digits) return false;
                if (negative) power = -power;
            }
            memcpy(out->t[out->n].sym, text + start, end - start);
            out->t[out->n].sym[end - start] = 0;
            out->t[out->n].exp = divide ? -power : power;
            out->n++;
        }
        if (!text[i]) return true;
        if (text[i] == '/') divide = true;
        else if (text[i] != '*') return false;
        i++;
    }
}

/* Unit.Terms: the display text of the unit, or - without one - its base symbols when the scale is 1; false when it has no such name. A unit with an offset
 * or conversion functions counts as its reference unit (Unit.LinearPart). */
FIRE_FN bool unitTermsOf(uint32_t u, UnitTerms* out) {
    const UnitDef* d = &g_ud[u];
    int i, o, order[FIRE_NDIMS];
    if (d->display && unitLinear(u)) return unitTermsOfText(d->display, out);
    if (fabs(d->scale - 1.0) > 1e-12) return false;
    out->n = 0;
    unitDimOrder(order);
    for (o = 0; o < FIRE_NDIMS; o++) {
        i = order[o];
        if (!d->dims[i]) continue;
        if (strlen(g_dimNames[i]) >= sizeof out->t[0].sym || out->n == FIRE_UNIT_TERMS) return false;
        strcpy(out->t[out->n].sym, g_dimNames[i]);
        out->t[out->n].exp = d->dims[i];
        out->n++;
    }
    return true;
}

/* Unit.MergeTerms: the powers of `more` (times `sign`) added; false when the list is full. */
FIRE_FN bool unitMergeTerms(UnitTerms* terms, const UnitTerms* more, int sign) {
    int m, k;
    for (m = 0; m < more->n; m++) {
        int e = sign * more->t[m].exp;
        for (k = 0; k < terms->n && strcmp(terms->t[k].sym, more->t[m].sym) != 0; k++) { }
        if (k == terms->n) {
            if (terms->n == FIRE_UNIT_TERMS) return false;
            terms->t[terms->n] = more->t[m];
            terms->t[terms->n].exp = e;
            terms->n++;
        } else if (terms->t[k].exp + e == 0) {
            memmove(&terms->t[k], &terms->t[k + 1], (size_t)(terms->n - k - 1) * sizeof(UnitTerm));
            terms->n--;
        } else terms->t[k].exp += e;
    }
    return true;
}

FIRE_FN bool unitPrefixableBase(const char* s) {
    return strcmp(s, "m") == 0 || strcmp(s, "g") == 0 || strcmp(s, "s") == 0 || strcmp(s, "b") == 0 || strcmp(s, "B") == 0 || strcmp(s, "l") == 0;
}
FIRE_FN bool unitPrefixFactor(fire_char16 c, double* f);
FIRE_FN bool unitPrefixAllowed(fire_char16 prefix, const char* symbol);
/* Unit.SplitBuiltIn: a prefixable unit of fire alone or with a prefix (`mm`, `kg`): the unit (`base` points into `sym`) and the factor of the prefix. */
FIRE_FN bool unitSplitBuiltIn(const char* sym, const char** base, double* prefix) {
    const unsigned char* s = (const unsigned char*)sym;
    fire_char16 c;
    const char* rest;
    uint32_t i;
    *base = sym;
    *prefix = 1;
    if (unitPrefixableBase(sym)) return true;
    if (strcmp(sym, "min") == 0 || strcmp(sym, "h") == 0 || strcmp(sym, "d") == 0) return false;
    for (i = 0; i < g_textUnitCount; i++) if (strcmp(g_textUnits[i].symbol, sym) == 0) return false;   /* (a unit of the program) */
    if (s[0] < 0x80) { c = s[0]; rest = sym + 1; }
    else if (s[0] == 0xC2 && s[1] == 0xB5) { c = 0xB5; rest = sym + 2; }
    else if (s[0] == 0xCE && s[1] == 0xBC) { c = 0x3BC; rest = sym + 2; }
    else return false;
    if (!*rest || !unitPrefixableBase(rest) || !unitPrefixFactor(c, prefix) || !unitPrefixAllowed(c, rest)) return false;
    *base = rest;
    return true;
}

/* Unit.SimplifyTerms */
FIRE_FN void unitSimplifyTerms(UnitTerms* terms) {
    static const char* const prefixText[] = { "f", "p", "n", "\xC2\xB5", "m", "c", "d", "h", "k", "M", "G" };
    static const fire_char16 prefixChar[] = { 'f', 'p', 'n', 0xB5, 'm', 'c', 'd', 'h', 'k', 'M', 'G' };
    static const double prefixFactor[] = { 1e-15, 1e-12, 1e-9, 1e-6, 1e-3, 1e-2, 1e-1, 1e2, 1e3, 1e6, 1e9 };
    const char* bases[FIRE_UNIT_TERMS];
    double prefixes[FIRE_UNIT_TERMS], factor = 1;
    bool drop[FIRE_UNIT_TERMS], any = false;
    int k, j, p;
    for (k = 0; k < terms->n; k++) {
        drop[k] = false;
        if (!unitSplitBuiltIn(terms->t[k].sym, &bases[k], &prefixes[k])) bases[k] = NULL;
    }
    for (k = 0; k < terms->n; k++) {
        int sum = 0, count = 0;
        if (!bases[k] || drop[k]) continue;
        for (j = k; j < terms->n; j++) if (bases[j] && strcmp(bases[j], bases[k]) == 0) { sum += terms->t[j].exp; count++; }
        if (sum != 0 || count < 2) continue;
        for (j = k; j < terms->n; j++)
            if (bases[j] && strcmp(bases[j], bases[k]) == 0) { drop[j] = true; factor *= pow(prefixes[j], terms->t[j].exp); }
        any = true;
    }
    if (!any) return;
    for (k = 0; k < terms->n; k++) {
        double wanted;
        char sym[32];
        bool found = false;
        UnitTerms kept, result;
        if (drop[k] || !bases[k]) continue;
        wanted = prefixes[k] * pow(factor, 1.0 / terms->t[k].exp);
        if (fabs(wanted - 1) <= 1e-9) { snprintf(sym, sizeof sym, "%s", bases[k]); found = true; }
        for (p = 0; p < 11 && !found; p++)
            if (fabs(wanted / prefixFactor[p] - 1) <= 1e-9 && unitPrefixAllowed(prefixChar[p], bases[k])) { snprintf(sym, sizeof sym, "%s%s", prefixText[p], bases[k]); found = true; }
        if (!found) continue;
        kept.n = 0;
        for (j = 0; j < terms->n; j++) {
            if (drop[j]) continue;
            kept.t[kept.n] = terms->t[j];
            if (j == k) snprintf(kept.t[kept.n].sym, sizeof kept.t[kept.n].sym, "%s", sym);
            kept.n++;
        }
        result.n = 0;
        unitMergeTerms(&result, &kept, 1);
        *terms = result;
        return;
    }
}

/* Unit.RenderTerms: `kg*m/s^2`, `ms^-1` when nothing is multiplied; a new text (malloc), null for no terms. */
FIRE_FN char* unitRenderTerms(const UnitTerms* terms) {
    fire_TextBuf t;
    char tmp[16];
    char* out;
    int k, positives = 0;
    bool first = true;
    if (terms->n == 0) return NULL;
    t.n = 0;
    for (k = 0; k < terms->n; k++) if (terms->t[k].exp > 0) positives++;
    if (!positives) {
        for (k = 0; k < terms->n; k++) { if (k) fire_put(&t, "*"); fire_put(&t, terms->t[k].sym); snprintf(tmp, sizeof tmp, "^%d", terms->t[k].exp); fire_put(&t, tmp); }
    } else {
        for (k = 0; k < terms->n; k++)
            if (terms->t[k].exp > 0) { if (!first) fire_put(&t, "*"); first = false; fire_put(&t, terms->t[k].sym); if (terms->t[k].exp != 1) { snprintf(tmp, sizeof tmp, "^%d", terms->t[k].exp); fire_put(&t, tmp); } }
        first = true;
        for (k = 0; k < terms->n; k++)
            if (terms->t[k].exp < 0) { fire_put(&t, first ? "/" : "*"); first = false; fire_put(&t, terms->t[k].sym); if (terms->t[k].exp != -1) { snprintf(tmp, sizeof tmp, "^%d", -terms->t[k].exp); fire_put(&t, tmp); } }
    }
    out = (char*)fire_malloc(t.n + 1);
    if (!out) outOfMemory();
    memcpy(out, t.buf, t.n);
    out[t.n] = 0;
    return out;
}

/* Unit.CombinedName: the name of the product (`sign` 1) or the quotient (-1) of two units (a new text), null when one of them has none. */
FIRE_FN char* unitCombinedName(uint32_t a, uint32_t b, int sign) {
    UnitTerms ta, tb;
    if (!unitTermsOf(a, &ta) || !unitTermsOf(b, &tb) || !unitMergeTerms(&ta, &tb, sign)) return NULL;
    unitSimplifyTerms(&ta);
    return unitRenderTerms(&ta);
}

/* Unit.Multiply / Unit.Divide: a unit without dimensions leaves the other one as it is; the name keeps the symbols of both (`kg*m/s^2`, `mm^2`). */
FIRE_FN uint32_t unitMul(uint32_t a, uint32_t b) {
    const UnitDef* x;
    const UnitDef* y;
    int32_t dims[FIRE_NDIMS];
    char* display;
    uint32_t id;
    int i;
    if (unitIsUnitless(b)) return a;
    if (unitIsUnitless(a)) return b;
    x = &g_ud[a];
    y = &g_ud[b];
    for (i = 0; i < FIRE_NDIMS; i++) dims[i] = x->dims[i] + y->dims[i];
    display = unitDimsZero(dims) ? NULL : unitCombinedName(a, b, 1);
    id = unitIntern(dims, x->scale * y->scale, display);
    if (display && g_ud[id].display != display) free(display);   /* an equal unit existed */
    return id;
}
FIRE_FN uint32_t unitDiv(uint32_t a, uint32_t b) {
    const UnitDef* x;
    const UnitDef* y;
    int32_t dims[FIRE_NDIMS];
    char* display;
    uint32_t id;
    int i;
    if (unitIsUnitless(b)) return a;
    x = &g_ud[a];
    y = &g_ud[b];
    for (i = 0; i < FIRE_NDIMS; i++) dims[i] = x->dims[i] - y->dims[i];
    display = unitDimsZero(dims) ? NULL : unitCombinedName(a, b, -1);
    id = unitIntern(dims, x->scale / y->scale, display);
    if (display && g_ud[id].display != display) free(display);
    return id;
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Units named by a text (`"5mm".ToFloat()`, Unit.ParseKnown): the units of fire without a prefix and the units of the program (by symbol and by name) are
 * rows of a generated table (`g_textUnits`, set by the program before it runs); a prefix in front of a prefixable row and the combinations (`km/h`,
 * `kg*m/s^2`) are made here, like the VM makes them. An unknown word is no unit here.
 * --------------------------------------------------------------------------------------------------------------------- */

/* Unit.IsUnitLetter: ASCII letters, the micro sign and the Greek mu. */
FIRE_FN bool unitIsLetter(fire_char16 c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == 0xB5 || c == 0x3BC; }
/* Unit.Prefixes */
FIRE_FN bool unitPrefixFactor(fire_char16 c, double* f) {
    switch (c) {
        case 'f': *f = 1e-15; return true;
        case 'p': *f = 1e-12; return true;
        case 'n': *f = 1e-9; return true;
        case 0xB5: case 0x3BC: case 'u': *f = 1e-6; return true;
        case 'm': *f = 1e-3; return true;
        case 'c': *f = 1e-2; return true;
        case 'd': *f = 1e-1; return true;
        case 'h': *f = 1e2; return true;
        case 'k': *f = 1e3; return true;
        case 'M': *f = 1e6; return true;
        case 'G': *f = 1e9; return true;
        default: return false;
    }
}
/* Unit.PrefixAllowed: deci and hecto not in front of the bit and the byte. */
FIRE_FN bool unitPrefixAllowed(fire_char16 prefix, const char* symbol) {
    return !((prefix == 'd' || prefix == 'h') && (strcmp(symbol, "b") == 0 || strcmp(symbol, "B") == 0));
}
/* The UTF-8 of unit letters (and `*`, `/`, `^`, digits, `-`) into `out` (size `cap`); false when it does not fit. */
FIRE_FN bool unitTextUtf8(const fire_char16* s, uint32_t n, char* out, size_t cap) {
    size_t k = 0;
    uint32_t i;
    for (i = 0; i < n; i++) {
        fire_char16 c = s[i];
        if (c < 0x80) { if (k + 1 >= cap) return false; out[k++] = (char)c; }
        else { if (k + 2 >= cap || c >= 0x800) return false; out[k++] = (char)(0xC0 | (c >> 6)); out[k++] = (char)(0x80 | (c & 0x3F)); }
    }
    out[k] = 0;
    return true;
}
/* unitIntern with a display text that is only borrowed: a new unit gets its own copy. */
FIRE_FN uint32_t unitInternText(const int32_t* dims, double scale, const char* display) {
    uint32_t before = g_udCount, id = unitIntern(dims, scale, display);
    if (id == before && g_udCount == before + 1) {
        size_t l = strlen(display);
        char* copy = (char*)fire_malloc(l + 1);
        if (!copy) outOfMemory();
        memcpy(copy, display, l + 1);
        g_ud[id].display = copy;
    }
    return id;
}
/* Unit.ParseWith for one word: an exact symbol (of fire first, then of the program - the unit wins over a prefix), then a prefix in front of a
 * prefixable row. */
FIRE_FN bool unitOfWord(const fire_char16* w, uint32_t n, uint32_t* out) {
    char word[64];
    uint32_t i;
    double f;
    if (n == 0 || !unitTextUtf8(w, n, word, sizeof word)) return false;
    for (i = 0; i < g_textUnitCount; i++)
        if (strcmp(g_textUnits[i].symbol, word) == 0) { *out = g_textUnits[i].unit; return true; }
    if (n >= 2 && unitPrefixFactor(w[0], &f)) {
        const char* rest = word + (w[0] < 0x80 ? 1 : 2);
        for (i = 0; i < g_textUnitCount; i++) {
            const TextUnit* t = &g_textUnits[i];
            if (t->prefixable && strcmp(t->symbol, rest) == 0 && unitPrefixAllowed(w[0], t->symbol)) {
                *out = unitInternText(g_ud[t->unit].dims, f * g_ud[t->unit].scale, word);
                return true;
            }
        }
    }
    return false;
}
/* Unit.ParseKnown: the unit a text names after its number (`mm`, `km/h`, `kg*m/s^2`, `m^2`); a unit with an offset or conversion functions only alone. */
FIRE_FN bool unitOfText(const fire_char16* s, uint32_t n, uint32_t* out) {
    int32_t dims[FIRE_NDIMS];
    double scale = 1.0;
    bool divide = false, combined = false;
    uint32_t i, f;
    char display[128];
    int d;
    fire_char16 caret[128];
    /* (Unit.CaretExponents: the power written as digits right after a symbol, `m3`, `m/s2`, is `m^3`, `m/s^2`) */
    for (i = 1; i < n; i++) if (s[i] >= '0' && s[i] <= '9' && unitIsLetter(s[i - 1])) break;
    if (i < n) {
        uint32_t k = 0;
        for (i = 0; i < n; i++) {
            if (k + 2 >= 128) return false;
            if (i > 0 && s[i] >= '0' && s[i] <= '9' && unitIsLetter(s[i - 1])) caret[k++] = '^';
            caret[k++] = s[i];
        }
        s = caret;
        n = k;
    }
    for (i = 0; i < n; i++) {
        if (s[i] == '*' || s[i] == '/' || s[i] == '^') combined = true;
        else if (!unitIsLetter(s[i]) && !(s[i] >= '0' && s[i] <= '9') && s[i] != '-') return false;
    }
    if (!combined) {
        for (i = 0; i < n; i++) if (!unitIsLetter(s[i])) return false;
        return unitOfWord(s, n, out);
    }
    if (!unitTextUtf8(s, n, display, sizeof display)) return false;
    memset(dims, 0, sizeof dims);
    i = 0;
    for (;;) {
        uint32_t start = i, p, count;
        int power = 1;
        const UnitDef* u;
        while (i < n && unitIsLetter(s[i])) i++;
        if (i == start || !unitOfWord(s + start, i - start, &f)) return false;
        if (!unitLinear(f) || g_ud[f].ulconv >= 0) return false;
        if (i < n && s[i] == '^') {
            bool negative = false;
            uint32_t digits;
            i++;
            if (i < n && s[i] == '-') { negative = true; i++; }
            digits = i;
            power = 0;
            while (i < n && s[i] >= '0' && s[i] <= '9') power = power * 10 + (s[i++] - '0');
            if (i == digits || i - digits > 2) return false;
            if (negative) power = -power;
        }
        u = &g_ud[f];
        count = (uint32_t)(power < 0 ? -power : power);
        for (p = 0; p < count; p++) {
            /* (Unit.Divide / Unit.Multiply, the same steps: a factor without dimensions leaves the other one as it is) */
            if (divide != (power < 0)) {
                if (!unitDimsZero(u->dims)) { for (d = 0; d < FIRE_NDIMS; d++) dims[d] -= u->dims[d]; scale = scale / u->scale; }
            } else if (!unitDimsZero(u->dims)) {
                if (unitDimsZero(dims)) { memcpy(dims, u->dims, sizeof dims); scale = u->scale; }
                else { for (d = 0; d < FIRE_NDIMS; d++) dims[d] += u->dims[d]; scale = scale * u->scale; }
            }
        }
        if (i == n) break;
        if (s[i] == '/') divide = true;
        else if (s[i] != '*') return false;
        i++;
    }
    {
        /* the name of the unit (Unit.ParseCombined): the parts merged and simplified (`m*m/s/s` is `m^2/s^2`, `m/mm*s` is `ms^-1`) */
        UnitTerms written, merged;
        char* name = NULL;
        merged.n = 0;
        if (unitTermsOfText(display, &written) && unitMergeTerms(&merged, &written, 1)) {
            unitSimplifyTerms(&merged);
            name = unitRenderTerms(&merged);
        }
        *out = unitInternText(dims, scale, name ? name : display);
        free(name);
    }
    return true;
}


/* ---------------------------------------------------------------------------------------------------------------------
 * Heap values. Two kinds of lifetime:
 *  * strings (UTF-16, like the VM) and lambdas are values that are shared freely (`var t = s`, stored in fields and arrays, returned).
 *    They are *counted*:
 *      - a *storage location* (variable, parameter, field, array element, static) holds one count of what it contains;
 *      - a stack temporary holds nothing: a fresh value is pushed on the *temporary pool* (count 1) and the scope that created it releases everything above
 *        its mark when it is left (so a temporary lives until the end of its scope);
 *      - `return` retains the value for the trip and the caller adopts it onto its pool (see `adopt`).
 *    Constants live in static storage and are immortal (never counted).
 *  * objects, arrays and byte buffers have exactly one *owner* (SPEC 2): a scope or another object. They are destroyed with it and never counted (see the
 *    ownership section).
 * Every heap value starts with its header (`h`): a pointer to the value is a pointer to its header.
 * --------------------------------------------------------------------------------------------------------------------- */
#define IMMORTAL 0xFFFFFFFFu
enum { R_Str, R_Lam, R_Bytes };

struct Ref {
    uint32_t rc;     /* number of holders; IMMORTAL for constants */
    uint8_t type;    /* R_Str / R_Lam / R_Bytes (the temporary copy of bytesArg); R_SHARED on top: counted atomically */
};
/* Strings without the GIL (docs/ROADMAP_TASKS.md step 1b): a string belongs to one thread, its counts are plain. Where it would cross to another thread
 * (`taking`, `sync`, `handover`, the arguments of `fire global` and of actor messages, the value of `terminate`) it is copied (strCross). Only the global
 * scope is shared: a string (or lambda) that goes into it gets R_SHARED from whoever stores it (refShare) and is counted atomically from then on.
 * A fire thread that reads one out of the shared domain - a global, a static field, a field or an element of its objects and arrays - does not borrow
 * it: it takes a count of its own at the read, under the read side of the globals' lock (FIRE_DOM_TAKE, FIRE_DOM_LOAD), held by its temporary pool
 * until the scope ends. Like `taking`, without the copy: the text never changes, only the count is shared. So the main program (or a section) may
 * replace the value in the domain as soon as the thread lets go of the read side - at a safe point, in a native - and the thread's temporary stays.
 * With the GIL nothing of this is needed: FIRE_STR_CROSS is off. */
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
#define FIRE_STR_CROSS 1
#endif
#define R_SHARED 0x80u
#define R_KIND(r) ((r)->type & 0x7Fu)

/* Immutable UTF-16 string. A heap string stores its characters right behind the header. */
typedef struct Str {
    Ref h;
    uint32_t length;
    const fire_char16* data;
} Str;

/* A type argument (`int`, `Dog`, `in cm`) of an object (`new Box<int>()`) or of a call of a generic method: what a declaration with that type parameter takes
 * (generated once per text, see DeclaredType of the VM). A number type argument also has its kind and the conversion into its unit (`int`: into no unit,
 * `int : cm`: into cm; null for `int : any`). */
/* `arrElem`: the element type + 1 of a typed array for this type argument (`int`, `float`, `bool`, `char` without a unit: `new T[n]` of `List<int>` is
 * raw, OpCode.TypeArrayOfParam); 0 for any other. */
/* `arrClass`: for a class, an interface or `string` (arrElem is E_CLASS + 1 then) the 1-based index of the entry in g_arrClasses (ROADMAP 19). */
/* `isA`: for a class the names of the types it is (itself, its bases, their interfaces; NULL-terminated) - a `List<Dog>` goes where a `List<Animal>` is
 * declared (typeNameIn); NULL for anything else. */
/* `arrMap`: a TArg of a library module (linkage static/shared, FIRE_MODULES): `arrClass` is the module's number, the entry is `arrMap[arrClass]` (the
 * program's table fire_arrc_M - g_arrClasses has the entries of every module); NULL: `arrClass` is the entry. */
/* `variance`: for a generic interface that declares one (TYPING 3.2) a character per type parameter - '+' `out T`, '-' `in T`, '=' none; NULL: invariant
 * (a class, an interface without one). */
/* A type argument that is a generic type with type arguments of its own, "List<int>" (DECISIONS Nachtrag 19.12.2026 (3)): `args`/`nargs` those (NULL: `any`);
 * `head` the name of its class or interface as the program knows it ("List", "Box`1") - for every class type argument; `objArg` the k-th type argument of
 * an object as that class (its targOf_ functions; for the check of an element); `asArg` the k-th type argument of `cls` - the class itself, a base class or
 * an interface - for this type argument (NULL: no generic type in its chain). A nested one the code makes at run time (`new List<List<T>>()`): fireTArgCompose. */
typedef struct TArg TArg;
struct TArg { const char* display; bool (*holds)(Value); bool isFloat; uint8_t kind; Value (*adapt)(Value); uint8_t arrElem; uint32_t arrClass; const char* const* isA; const uint32_t* arrMap;
    const char* head; const TArg* const* args; uint32_t nargs; const TArg* (*objArg)(struct Obj* o, int k); const TArg* (*asArg)(const TArg* self, const char* cls, int k);
    const char* variance; };
/* The type arguments of an object or a call, one per type parameter (null: not known); interned, never freed. */
typedef const TArg* const* TArgs;

/* Owned values: the header they share. An owner is an OwnList (for a scope a local of the generated function, for an object the `owned` list in its header); it
 * holds its members in creation order, which is the order they are destroyed in. */
enum { O_Object, O_Array, O_Buffer, O_Lambda };

struct Owned {
    Owned* prev;
    Owned* next;
    OwnList* owner;    /* the list this value is in; null while it travels as a return value to its new owner */
    uint32_t slot;     /* the slot in the handle table (see below) */
    FireGen gen;       /* ... and its generation */
    uint8_t okind;     /* O_Object / O_Array / O_Buffer / O_Lambda */
    uint8_t flags;     /* bit 0: destroyed (or being destroyed) */
};

#define FIRE_VM_SCOPE_LIST 0x5C09u   /* (OwnList.depth of a scope of the VM: a scope of a call or block, vm_dangle.c) */
struct OwnList {
    Owned* head;
    Owned* tail;
    uint32_t mark;     /* scopes: height of the temporary pool when the scope was entered */
    uint32_t depth;    /* (unused by the runtime: the VM in C marks the lists of its scopes with it, FIRE_VM_SCOPE_LIST) */
    OwnList* parent;   /* scopes: the enclosing scope (TakeUpwards; set only when the program uses it) */
    Owned* holder;     /* object lists: the object that owns the list (null for a scope) */
    OwnList* home;     /* the statement temporaries of a scope (SPEC 2.1): that scope's list (null for any other list) */
};

/* A lambda value: the function, the values it captured when it was created (copies, SPEC 4.2.1) and the `on` target (`this`). It is counted (Ref: the
 * memory, also for the natives that keep a callback) and owned like an array (docs/ROADMAP_TASKS.md step 8): `o` is its place in the owner structure - when
 * its owner ends it is destroyed (a call is the DestroyedException), its memory goes when the last count does (freeRef) - and `store` holds what it owns:
 * the copies of its captures (`taking`, a variable without a word) and what `handover` moved into it. */
typedef struct Lam {
    Ref h;
    Owned o;
    OwnList store;
    uint32_t nparams;
    uint32_t ncaps;
    uint32_t nreq;     /* parameters without a default value (they come first) */
    uint32_t home;     /* where its calls run (docs/ROADMAP_TASKS.md step 8 (e)): 0 here, 1 its target is an object of the main program (a call in a fire thread
                        * is a job there), 2 an object of another fire thread (homeBox) or an actor - set when it goes to another thread */
    void* homeBox;     /* home 2: the fire thread its target lives in (its ThreadRec, counted; NULL: an actor, or a build with the GIL) */
    Value on;
    Value (*fn)(Value lam, const Value* args);
    Value (*dflt)(Value lam, uint32_t index);   /* the default value of parameter `index` (null: the lambda has none) */
    TArgs targs;      /* the type arguments of the generic code it was made in that its body uses (null: none) */
    const char* origin;   /* a method reference (`obj.Method`, `Class.Method` as a value - SPEC 4.2.2): the method it calls (null: a lambda written as one) */
    const char* const* ptypes;   /* the types of its parameters as overload descriptors ("k:int", "c:Dog", "": any; nparams of them - TYPING phase 4, R4), null: not known */
    const char* const* psigs;    /* its full signature (lambdaSigFits): per parameter the full type ("int[]", "List<int>", "any"), at index nparams that of its result
                                  * ("": not known before it is called); with it `ptypes` has nparams + 1 entries, the last the descriptor of the result. null: not known */
#ifdef FIRE_REFLECTION
    const char* const* sel;   /* a selector lambda (`c => c.radius`): the member chain (SPEC 8.13), else null */
    uint32_t nsel;
#endif
#ifdef __cplusplus
    Value* caps() { return (Value*)((char*)this + FIRE_HDR(Lam)); }
#endif
} Lam;
FIRE_FN Value* lamCaps(Lam* l) { return (Value*)((char*)l + FIRE_HDR(Lam)); }
/* The lambda of an owner header with okind O_Lambda. */
FIRE_FN Lam* lamOfOwned(Owned* o) { return (Lam*)(void*)((char*)o - offsetof(Lam, o)); }
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
FIRE_FN void lamHomeRetain(void* box);   /* (the ThreadRec of a lambda's home: counted while a lambda names it) */
FIRE_FN void lamHomeDrop(void* box);
#define FIRE_LAM_HOME_RETAIN(b) do { if (b) lamHomeRetain(b); } while (0)
#define FIRE_LAM_HOME_DROP(b) do { if (b) lamHomeDrop(b); } while (0)
#else
#define FIRE_LAM_HOME_RETAIN(b) ((void)0)
#define FIRE_LAM_HOME_DROP(b) ((void)0)
#endif

/* A scope's list that starts at `mark` (the height of the temporary pool) - as a value: the generated code declares its lists with it (`OwnList O = scopeList(poolMark())`;
 * C89 compilers like Open Watcom take no aggregate initializer that is not constant). */
FIRE_FN OwnList scopeList(uint32_t mark) {
    OwnList l;
    l.head = l.tail = NULL;
    l.mark = mark;
    l.depth = 0;
    l.parent = NULL;
    l.holder = NULL;
    l.home = NULL;
    return l;
}
#ifdef FIRE_UNOPT_MACROS
#define scopeList(mark) ((OwnList){NULL, NULL, (mark), 0, NULL, NULL, NULL})
#endif
/* The lists of the scopes of a generated function, all at once (a function optimised for size: one call instead of one per list). `kinds`: two characters per list -
 * its mark ('f' the end of the pool: a list of statement temporaries, 'p' the pool's height now, 'z' 0) and its home ('-' none, else '0' + the index of the list). */
FIRE_FN uint32_t poolMark(void);
FIRE_FN void scopeListsInit(OwnList* l, int n, const char* kinds) {
    int i;
    for (i = 0; i < n; i++) {
        char k = kinds[2 * i], h = kinds[2 * i + 1];
        l[i] = scopeList(k == 'f' ? 0xFFFFFFFFu : k == 'p' ? poolMark() : 0);
        if (h != '-') l[i].home = &l[(unsigned char)h - '0'];
    }
}
FIRE_FN void ownListInit(OwnList* l, uint32_t mark, Owned* holder) {
    l->head = l->tail = NULL;
    l->mark = mark;
    l->depth = 0;
    l->parent = NULL;
    l->holder = holder;
    l->home = NULL;
}

/* The element types of typed arrays (`int a[]`, `int[8] a[]`, `float[32] a[]`, `bool a[]`, `char a[]`, `byte a[]`; SPEC 8.4.2) - the same numbers as
 * Values.ArrayElem of the VM. */
enum { E_None, E_I8, E_I16, E_I32, E_I64, E_F8, E_F16, E_F32, E_F64, E_Bool, E_Char, E_U8 };
/* An array of a class, an interface, a record, a string or an enum (`Dog pets[]`, ROADMAP 19; Values.ArrayElem.Class): the elements stay Values; with TU_CLASS
 * the `unit` of its ArrTyped is the 1-based index of its entry in g_arrClasses (what fits, the name, what a defined one starts with). */
enum { E_CLASS = 13 };
/* (`isA`: like TArg.isA - a Dog array goes where an Animal array is declared and keeps its element type) */
typedef struct ArrClass { bool (*fits)(Value v); const char* display; Value (*zero)(void); const char* const* isA;
    const struct TArg* targ; /* (an entry fire_arrClassOfComposed made: the type arguments an element has to have too; else NULL) */ } ArrClass;
extern FIRE_RT_DATA const ArrClass* g_arrClasses;
extern FIRE_RT_DATA uint32_t g_arrClassCount;   /* (its entries; a plugin adds its own) */

/* What a typed array has more than an untyped one. Its elements are usually packed: one C number per element (int8_t ... int64_t, float, Real, bool as
 * uint8_t, char as uint16_t) instead of a Value. `undefined` is a rarely used value of the type (the hint: INT8_MIN ..., a NaN with a fixed payload, 0xFF for
 * byte, 0xFFFF for char, 2 for bool); only when the hint is stored as a real number is a bit set in `real` (allocated then) - so reading looks at the mask only
 * when it finds the hint. When a native function asks for the Values (`arrItems`), the elements are unpacked once; the type stays and is still enforced. */
typedef struct ArrTyped {
    void* data;              /* packed: the numbers; else: the Values (when they are not the ones that follow the header) */
    uint8_t* real;           /* packed: bit i = element i holds the hint as a real number (NULL: none does) */
    Value unitText;          /* the unit demand as the messages show it ("cm", "(no unit)") */
    uint32_t unit;           /* the unit of the elements (with TU_UNIT) */
    uint8_t elem;            /* E_* */
    uint8_t packed;          /* the elements are packed numbers at `data` */
    uint8_t flags;           /* TU_*, below */
    uint8_t own;             /* AT_*: what is a block of its own (freed with the array) */
} ArrTyped;
enum { TU_UNIT = 1, TU_DIMONLY = 2, TU_ANY = 4, TU_DEFINED = 8, TU_CLASS = 16 };   /* a unit demand; of its dimension only (`: any m`); any unit (`: any`) - the two keep Values;
                                                                    * `defined int a[]`: the elements are never undefined (they start at 0) */
enum { AT_DATA = 1, AT_SELF = 2, AT_INLINE = 4 };   /* `data` / the ArrTyped itself are blocks of their own; AT_INLINE: the array has Values after its header */

/* Fixed-size array of Values (elements start as `undefined`). It owns the inner arrays that were made together with it (`new int[3][4]`, `[[1, 2], [3]]`), not
 * the elements that are assigned later. A typed array (`typed` not null) holds only values of its element type (see ArrTyped). */
struct Arr;
FIRE_FN Value* arrItems(struct Arr* a);
typedef struct Arr {
    Owned h;
    uint32_t length;
    OwnList* parts;
    ArrTyped* typed;
#ifdef __cplusplus
    Value* items() { return arrItems(this); }
#endif
} Arr;
FIRE_COLD FIRE_FN Value* arrUnpack(Arr* a);
/* The elements as Values. Of a packed typed array that unpacks it (once): code that knows typed arrays reads them with arrayGet/arrElemGet instead. */
FIRE_FN Value* arrItems(Arr* a) {
    if (FIRE_LIKELY(!a->typed)) return (Value*)((char*)a + FIRE_HDR(Arr));
    return a->typed->packed ? arrUnpack(a) : (Value*)a->typed->data;
}
/* The Values of an array without unpacking it: null for a packed one (which holds numbers only - nothing that is owned or counted). */
FIRE_FN Value* arrValues(Arr* a) {
    if (FIRE_LIKELY(!a->typed)) return (Value*)((char*)a + FIRE_HDR(Arr));
    return a->typed->packed ? NULL : (Value*)a->typed->data;
}

/* Byte buffer (`byte[]`). */
typedef struct Buf {
    Owned h;
    uint32_t length;   /* the number of elements: bytes, or the words of a buffer of machine words */
    uint8_t little;    /* the byte order the buffer is tagged with (metadata only: the bytes never change by themselves) */
    uint8_t elem;      /* the bytes of an element: 1, or the width of `word` for `word a[]` (FIRE_WORD_ELEM: sizeof(FireWord), in the VM the width of its program; SPEC 8.10; the words in the byte order of the machine) */
    uint8_t* data;     /* the bytes: right behind the header - or, in a package library, the memory of the buffer of the VM (see allocBufExternal) */
#ifdef __cplusplus
    uint8_t* bytes() { return data; }
#endif
} Buf;
FIRE_FN uint8_t* bufBytes(Buf* b) { return b->data; }
/* The size of a buffer in bytes (elements times their size). */
FIRE_FN uint32_t bufSize(const Buf* b) { return b->length * (uint32_t)b->elem; }   /* (in 32 bits: a size_t of 16-bit DOS would cut it) */
/* The words of a buffer of machine words. */
FIRE_FN FireWord* bufWords(Buf* b) { return (FireWord*)(void*)b->data; }

/* ---- Handles. A destroyed array or buffer must not be used any more (SPEC 2.5): in the checked modes a Value of an array or buffer carries the slot of its
 * header in a table of generations (`unit` = slot, `reserved` = generation); the slot of a
 * destroyed value gets a new generation, so a stale Value is recognized before the freed memory is touched. With FIRE_UNCHECKED (`#performance`) nothing
 * is checked and there is no table - unless the program takes pointers into arrays (FIRE_ELEMPTRS): those find their array in the table. */
/* FIRE_ELEMPTRS: the program takes pointers into arrays (`ref a[i]`) - they find their array in the slot table (a typed array converts what is written
 * through them), also with `#performance`, where FIRE_PTRBOUNDS (the bounds checks) is off. */
#if defined(FIRE_PTRBOUNDS) && !defined(FIRE_ELEMPTRS)
#define FIRE_ELEMPTRS 1
#endif
#if !defined(FIRE_UNCHECKED) || defined(FIRE_ELEMPTRS)
#define FIRE_SLOTS 1
#endif
#if defined(FIRE_ELEMPTRS) || (defined(FIRE_HEAP_STATS) && defined(FIRE_SLOTS))
#define FIRE_SLOT_HDR 1   /* the table knows the header in each slot (FIRE_HEAP_STATS: the report walks it) */
#endif
#ifdef FIRE_SLOTS
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
/* Without the GIL (docs/ROADMAP_TASKS.md step 1c) the table is read by every thread while others add slots: it is made of segments that never move (a
 * directory of FIRE_SLOT_SEGS pointers to FIRE_SLOT_SEG entries each - the same two loads as the one array), the slots an owner frees are kept by its thread
 * (a cache of up to FIRE_SLOT_CACHE, exchanged half by half with the shared stack under g_slotM), and a generation is read and written atomically (a stale
 * Value of an object another thread destroys or got handed over reads it while that thread writes it). */
#define FIRE_SLOT_SEGMENTS 1
#ifndef FIRE_UNCHECKED
/* (the slot knows whether its object or array is of the shared domain - see "The domain in the slot" at slotDomGet) */
#define FIRE_SLOT_DOM 1
#endif
#endif
/* One slot: its generation and - when the table knows it - the header of the value in it, side by side (one load for `arrOf` and the check). */
typedef struct SlotEntry {
#ifdef FIRE_SLOT_HDR
    Owned* hdr;
#endif
    FireGen gen;
#ifdef FIRE_SLOT_SEGMENTS
    FireGen born;   /* (see SlotTable.born) */
#endif
#ifdef FIRE_SLOT_DOM
    uint8_t dom;    /* (1: an object or array of the shared domain - see slotDomGet) */
#ifndef FIRE_SLOT_HDR
    uint8_t pad_[3];   /* (8 bytes: an entry is found with a shift) */
#endif
#endif
} SlotEntry;
#ifdef FIRE_SLOT_SEGMENTS
#define FIRE_SLOT_SEG_SHIFT 14
#define FIRE_SLOT_SEG (1u << FIRE_SLOT_SEG_SHIFT)
#define FIRE_SLOT_SEGS (1u << 14)
typedef struct SlotTable {
    SlotEntry* seg[FIRE_SLOT_SEGS];
    fire_atomic32 count;   /* slots handed out so far (every one below lives in a segment) */
    uint32_t* freed;       /* the shared stack of free slots (under g_slotM) */
    uint32_t nfree, freedCap;
} SlotTable;
extern FIRE_RT_DATA SlotTable g_slots;
extern FIRE_RT_DATA fire_mutex g_slotM;
#define slotEntry(slot) (g_slots.seg[(uint32_t)(slot) >> FIRE_SLOT_SEG_SHIFT][(uint32_t)(slot) & (FIRE_SLOT_SEG - 1)])
#if defined(__GNUC__) || defined(__clang__)
#define slotGenGet(slot) __atomic_load_n(&slotEntry(slot).gen, __ATOMIC_RELAXED)
#define slotGenSet(slot, g) __atomic_store_n(&slotEntry(slot).gen, (FireGen)(g), __ATOMIC_RELAXED)
#else
#define slotGenGet(slot) (*(volatile FireGen*)&slotEntry(slot).gen)
#define slotGenSet(slot, g) (*(volatile FireGen*)&slotEntry(slot).gen = (FireGen)(g))
#endif
#if defined(__GNUC__) || defined(__clang__)
#define slotBornGet(slot) __atomic_load_n(&slotEntry(slot).born, __ATOMIC_RELAXED)
#define slotBornSet(slot, g) __atomic_store_n(&slotEntry(slot).born, (FireGen)(g), __ATOMIC_RELAXED)
#else
#define slotBornGet(slot) (*(volatile FireGen*)&slotEntry(slot).born)
#define slotBornSet(slot, g) (*(volatile FireGen*)&slotEntry(slot).born = (FireGen)(g))
#endif
#define slotInTable(slot) ((uint32_t)(slot) < fire_atomic_load(&g_slots.count))
#ifdef FIRE_SLOT_HDR
#define slotHdr(slot) (slotEntry(slot).hdr)
#endif
#ifdef FIRE_SLOT_DOM
/* The domain in the slot (docs/spec/THREADING_DESIGN.md 7.1, ROADMAP 1f). An object or array of the shared domain (flag 64) has the mark in its slot too:
 * the slot table is never freed, so a fire thread that does not hold the read side of the globals' lock learns from it - without touching the memory of
 * the value, which the main program (or a section) may free at this very moment - that it has to take the read side first. leafAlive does that *before*
 * it compares the generation (FIRE_SLOT_TOUCH): a thread that sees the value alive holds the read side, and nobody frees what is of the domain while a
 * thread holds it (the main program and the sections destroy with the write side) - until the thread's next safe point. Set with the flag (the main
 * program or a section: before any thread can get the Value - through the lock), sticky while the value lives (a value that leaves the domain keeps it:
 * one wait too many at most), cleared when the slot gets a new value (slotAcquire) or its value moves into a thread (slotBump) - after the generation
 * changed: release here, acquire in the thread, so a thread that reads it cleared reads the new generation too. A buffer never has it (its elements are
 * shared memory without the lock - see "Global buffers" at bufRetire). */
#if defined(__GNUC__) || defined(__clang__)
#define slotEntryDomGet(e) __atomic_load_n(&(e)->dom, __ATOMIC_ACQUIRE)
#define slotEntryGenGet(e) __atomic_load_n(&(e)->gen, __ATOMIC_RELAXED)
#define slotDomSet(slot, x) __atomic_store_n(&slotEntry(slot).dom, (uint8_t)(x), __ATOMIC_RELEASE)
#else
#define slotEntryDomGet(e) (*(volatile uint8_t*)&(e)->dom)
#define slotEntryGenGet(e) (*(volatile FireGen*)&(e)->gen)
#define slotDomSet(slot, x) (*(volatile uint8_t*)&slotEntry(slot).dom = (uint8_t)(x))
#endif
#define slotDomGet(slot) slotEntryDomGet(&slotEntry(slot))
#endif
/* Takes up to `want` slots for this thread's cache (under g_slotM): freed ones first, then new ones - a new segment is made before its slots are handed out. */
FIRE_COLD FIRE_FN void slotRefill(uint32_t want) {
    fire_mutex_lock(&g_slotM);
    while (g_slotCache.n < want && g_slots.nfree) g_slotCache.slot[g_slotCache.n++] = g_slots.freed[--g_slots.nfree];
    while (g_slotCache.n < want) {
        uint32_t next = fire_atomic_load(&g_slots.count);
        uint32_t seg = next >> FIRE_SLOT_SEG_SHIFT;
        if (FIRE_UNLIKELY(seg >= FIRE_SLOT_SEGS)) { fire_mutex_unlock(&g_slotM); fatal("Too many objects, arrays and buffers at once."); }
        if (!g_slots.seg[seg]) {
            SlotEntry* e = (SlotEntry*)fire_calloc(FIRE_SLOT_SEG, sizeof(SlotEntry));
            if (!e) { fire_mutex_unlock(&g_slotM); outOfMemory(); }
            g_slots.seg[seg] = e;   /* (a thread reads it only for a slot it got after this, through the mutex or a Value handed over after it) */
        }
        g_slotCache.slot[g_slotCache.n++] = next;
        fire_atomic_store(&g_slots.count, next + 1);
    }
    fire_mutex_unlock(&g_slotM);
}
/* Gives the cache of this thread down to `keep` slots back to the shared stack (a full cache; a thread that ends: 0). */
FIRE_COLD FIRE_FN void slotSpill(uint32_t keep) {
    fire_mutex_lock(&g_slotM);
    while (g_slotCache.n > keep) {
        if (g_slots.nfree == g_slots.freedCap) {
            uint32_t cap = g_slots.freedCap ? g_slots.freedCap * 2 : 256;
            uint32_t* freed = (uint32_t*)fire_realloc(g_slots.freed, cap * sizeof(uint32_t));
            if (!freed) { fire_mutex_unlock(&g_slotM); outOfMemory(); }
            g_slots.freed = freed;
            g_slots.freedCap = cap;
        }
        g_slots.freed[g_slots.nfree++] = g_slotCache.slot[--g_slotCache.n];
    }
    fire_mutex_unlock(&g_slotM);
}
FIRE_FN void slotAcquire(Owned* o) {
    uint32_t slot;
    if (FIRE_UNLIKELY(!g_slotCache.n)) slotRefill(FIRE_SLOT_CACHE / 2);
    slot = g_slotCache.slot[--g_slotCache.n];
    o->slot = slot;
    o->gen = slotGenGet(slot);
#ifdef FIRE_SLOT_DOM
    if (FIRE_UNLIKELY(slotDomGet(slot))) slotDomSet(slot, 0);
#endif
#ifdef FIRE_SLOT_HDR
    slotHdr(slot) = o;
#endif
}
FIRE_FN void slotRelease(Owned* o) {
    uint32_t slot = o->slot;
    FireGen g = (FireGen)((slotGenGet(slot) + 1) & FIRE_GEN_MASK);
#ifdef FIRE_HEAP_STATS
    slotHdr(slot) = NULL;   /* (the report counts the slots that hold a value) */
#endif
    slotGenSet(slot, g);
    slotBornSet(slot, g);
    if (FIRE_UNLIKELY(g_slotCache.n == FIRE_SLOT_CACHE)) slotSpill(FIRE_SLOT_CACHE / 2);
    g_slotCache.slot[g_slotCache.n++] = slot;
}
#else
typedef struct SlotTable {
    SlotEntry* e;
    /* the generation of each slot when its value was made (or the slot was freed): a stale Value of the value that lives in the slot now - its generation
     * between `born` and `gen` - is a reference from before a `fire handover` (the value lives on in a thread under the next generation, handOverAll) */
    FireGen* born;
    uint32_t* freed;
    uint32_t count, cap, nfree, freedCap;
} SlotTable;
extern FIRE_RT_DATA SlotTable g_slots;
#define slotGenGet(slot) (g_slots.e[slot].gen)
#define slotGenSet(slot, g) (g_slots.e[slot].gen = (FireGen)(g))
#define slotBornGet(slot) (g_slots.born[slot])
#define slotBornSet(slot, g) (g_slots.born[slot] = (FireGen)(g))
#define slotInTable(slot) ((uint32_t)(slot) < g_slots.count)   /* (the entries above `count` were never handed out: not even written yet) */
#ifdef FIRE_SLOT_HDR
#define slotHdr(slot) (g_slots.e[slot].hdr)
#endif

FIRE_COLD FIRE_FN uint32_t slotGrow(void) {
    uint32_t cap = g_slots.cap ? g_slots.cap * 2 : 256;
    SlotEntry* e = (SlotEntry*)fire_realloc(g_slots.e, cap * sizeof(SlotEntry));
    FireGen* born;
    if (!e) outOfMemory();
    g_slots.e = e;   /* (the new entries are written when they are handed out - slotAcquire: pages of the table that no slot reached yet stay untouched) */
    born = (FireGen*)fire_realloc(g_slots.born, cap * sizeof(FireGen));
    if (!born) outOfMemory();
    g_slots.born = born;
    g_slots.cap = cap;
    return cap;
}
FIRE_FN void slotAcquire(Owned* o) {
    uint32_t slot;
    if (g_slots.nfree) slot = g_slots.freed[--g_slots.nfree];
    else {
        if (FIRE_UNLIKELY(g_slots.count >= g_slots.cap)) slotGrow();
        if (FIRE_UNLIKELY(g_slots.count >= FIRE_SLOT_MAX)) fatal("Too many objects, arrays and buffers at once.");
        slot = g_slots.count++;
        memset(&g_slots.e[slot], 0, sizeof(SlotEntry));
        g_slots.born[slot] = 0;
    }
    o->slot = slot;
    o->gen = slotGenGet(slot);
#ifdef FIRE_SLOT_HDR
    slotHdr(slot) = o;
#endif
}
FIRE_FN void slotRelease(Owned* o) {
    uint32_t slot = o->slot;
#ifdef FIRE_HEAP_STATS
    slotHdr(slot) = NULL;
#endif
    slotGenSet(slot, (slotGenGet(slot) + 1) & FIRE_GEN_MASK);
    slotBornSet(slot, slotGenGet(slot));
    if (g_slots.nfree == g_slots.freedCap) {
        uint32_t cap = g_slots.freedCap ? g_slots.freedCap * 2 : 256;
        uint32_t* freed = (uint32_t*)fire_realloc(g_slots.freed, cap * sizeof(uint32_t));
        if (!freed) outOfMemory();
        g_slots.freed = freed;
        g_slots.freedCap = cap;
    }
    g_slots.freed[g_slots.nfree++] = slot;
}
#endif
/* The next generation of a slot whose value lives on (a part that `fire handover` moves into a thread): every older Value of it is dead. */
FIRE_FN void slotBump(Owned* o) {
    slotGenSet(o->slot, (slotGenGet(o->slot) + 1) & FIRE_GEN_MASK);
    o->gen = slotGenGet(o->slot);
#ifdef FIRE_SLOT_DOM
    if (slotDomGet(o->slot)) slotDomSet(o->slot, 0);   /* (it is the thread's now - after the generation, see slotDomGet) */
#endif
}
#else
FIRE_FN void slotAcquire(Owned* o) { o->slot = 0; o->gen = 0; }
FIRE_FN void slotRelease(Owned* o) { (void)o; }
#endif

/* The handle of an object, array or buffer in a Value, and back. */
FIRE_FN void leafSet(Value* r, const Owned* h) {
    r->reserved = h->gen;
    r->unit = h->slot;
    r->p = h;
}
/* The slot of an object, array or buffer (or of the array or buffer of a pointer into it: wide only). */
#define FIRE_VSLOT(v) ((v).unit)
/* The header behind a Value of an object, array or buffer. */
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
/* (docs/ROADMAP_TASKS.md 1e) A fire thread that touches an object, array or buffer of the shared domain (flag 64, the global scope of the main program) takes the
 * read side of the globals' lock first; it keeps it until its next safe point. The main program and a thread that holds it pay one test of a flag. */
FIRE_FN void domReadEnter(void);
/* (the flags are read atomically: a record lent to this thread may be destroyed by its owner meanwhile - see the lent records) */
#if defined(__GNUC__) || defined(__clang__)
#define FIRE_FLAGS_READ(h) __atomic_load_n(&((Owned*)(h))->flags, __ATOMIC_RELAXED)
#define FIRE_FLAGS_OR(h, bits) ((void)__atomic_fetch_or(&((Owned*)(h))->flags, (uint8_t)(bits), __ATOMIC_RELAXED))
#else
#define FIRE_FLAGS_READ(h) (((const volatile Owned*)(h))->flags)
#define FIRE_FLAGS_OR(h, bits) ((void)(((Owned*)(h))->flags |= (uint8_t)(bits)))
#endif
#define FIRE_DOM_TOUCH(h) do { if (FIRE_UNLIKELY(FIRE_FLAGS_READ(h) & 64) && g_domReader == 1) domReadEnter(); } while (0)
#ifdef FIRE_SLOT_DOM
/* ... the same from the slot of a Value (see slotDomGet): the memory of the value is not touched before the thread holds the read side */
#define FIRE_SLOT_TOUCH(slot) do { if (FIRE_UNLIKELY(slotDomGet(slot)) && g_domReader == 1) domReadEnter(); } while (0)
#endif
/* A read of a global variable or a static field of the main program (the generator puts it before the read in code that may run on a fire thread). */
#define FIRE_DOM_READ() do { if (FIRE_UNLIKELY(g_domReader == 1)) domReadEnter(); } while (0)
#define FIRE_DOM_THREAD FIRE_UNLIKELY(g_domReader)   /* (is this a fire thread: the byte the reads look at anyway) */
#else
#define FIRE_DOM_TOUCH(h) ((void)0)
#define FIRE_FLAGS_READ(h) (((const Owned*)(h))->flags)
#define FIRE_FLAGS_OR(h, bits) ((void)(((Owned*)(h))->flags |= (uint8_t)(bits)))
#define FIRE_DOM_READ() ((void)0)
#define FIRE_DOM_THREAD FIRE_UNLIKELY(g_isThread)
#endif
/* What a fire thread reads out of the shared domain it *takes* (the rule of the loads, see "Strings without the GIL" at struct Ref): a string or a lambda
 * gets a count of the thread's own while the thread holds the read side (or the GIL) - on its temporary pool, let go of when the scope ends, like any
 * temporary the thread made itself. The value stays valid when the thread lets go of the read side (a safe point, a native) and the main program or a
 * section replaces it in the domain. No copy: what the domain holds is counted atomically (R_SHARED, set by whoever stored it) or immortal; with the GIL
 * the plain count is the GIL's. The main program pays one test of a byte per read (FIRE_DOM_THREAD) - for a global or static field the one it paid before. */
#ifdef FIRE_THREADS
FIRE_FN void domTake(Value v);
#define FIRE_DOM_TAKE(h, v) do { if (FIRE_DOM_THREAD && ((0x50u >> (v).kind) & 1u) != 0 && (FIRE_FLAGS_READ(h) & 64)) domTake(v); } while (0)
/* ... the read of a global or a static field itself, `dst = src` (of a number: FIRE_DOM_READ and the plain move). */
#define FIRE_DOM_LOAD(dst, src) do { \
    if (FIRE_DOM_THREAD) { \
        FIRE_DOM_READ(); \
        (dst) = (src); \
        if (((0x50u >> (dst).kind) & 1u) != 0) domTake(dst);   /* (isRef: a string, a lambda) */ \
    } else (dst) = (src); \
} while (0)
#else
#define FIRE_DOM_LOAD(dst, src) ((dst) = (src))
#define FIRE_DOM_TAKE(h, v) ((void)0)
#endif
/* A lock for a table of a package that says it is thread safe (`"threadSafe": true`: its natives run side by side on fire threads), held for a few
 * instructions only (it spins; a static one starts free). Where natives never run side by side - no threads, the GIL, the library of a package for the
 * VM - it is nothing. */
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
typedef fire_atomic32 fire_spin;
static inline void fire_spinLock(fire_spin* l) { while (fire_atomic_addAcqRel(l, 1) != 0) fire_atomic_addAcqRel(l, (uint32_t)-1); }
static inline void fire_spinUnlock(fire_spin* l) { fire_atomic_addAcqRel(l, (uint32_t)-1); }
#else
typedef int fire_spin;
#define fire_spinLock(l) ((void)(l))
#define fire_spinUnlock(l) ((void)(l))
#endif
/* (Its caller knows the value alive: it checked it with leafAlive, which took the read side for a value of the shared domain - see slotDomGet - and no
 * safe point came since. So the flag may be read here; mostly the thread holds the read side already, and this is one test.) */
FIRE_FN Owned* leafOf(Value v) {
    FIRE_DOM_TOUCH(v.p);
    return (Owned*)v.p;
}
#if defined(FIRE_UNOPT_MACROS) && !(defined(FIRE_THREADS) && defined(FIRE_NO_GIL))   /* (not with the flag of the shared domain of the threads) */
#define leafOf(v) ((Owned*)(v).p)
#endif
/* Do two Values of objects, arrays or buffers name the same one? (A `fire handover` gives a value the next generation; the address stays: `==` is true, as in the VM.) */
/* The address alone is not the identity: a destroyed one's memory (and its slot) can be had by a new one, and a stale reference must not equal it (SPEC 2.3:
 * `==` answers for a dead reference, it compares the object). The handle decides - the same slot and generation; another generation of the same slot only
 * when both are of the value that lives in the slot now (born .. gen: the generations a handover gave it). A dead reference equals what it referred to. */
FIRE_FN bool sameLeaf(Value a, Value b) {
#ifdef FIRE_SLOTS
    FireGen born, now;
    if (a.p != b.p) return false;
    if (FIRE_LIKELY(FIRE_VGEN(a) == FIRE_VGEN(b) && FIRE_VSLOT(a) == FIRE_VSLOT(b))) return true;
    if (FIRE_VSLOT(a) != FIRE_VSLOT(b) || !slotInTable(FIRE_VSLOT(a))) return false;
    born = slotBornGet(FIRE_VSLOT(a));
    now = (FireGen)((slotGenGet(FIRE_VSLOT(a)) - born) & FIRE_GEN_MASK);
    return ((FIRE_VGEN(a) - born) & FIRE_GEN_MASK) <= now && ((FIRE_VGEN(b) - born) & FIRE_GEN_MASK) <= now;
#else
    return a.p == b.p;
#endif
}
/* The same reference: the same object, array or buffer (sameLeaf), the same string or lambda (not the same text). */
FIRE_FN bool sameRef(Value a, Value b) {
    if (a.kind != b.kind) return false;
    if (a.kind == K_Class || a.kind == K_Array || a.kind == K_Buffer) return sameLeaf(a, b);
    return a.p == b.p;
}
/* What tells a live Value of an object, array or buffer apart (its address) - as a key. 0: none. */
/* (With the handle: the address and the generation the value was made with - `born` of its slot while it lives there, else its own - so a new one at the
 * address of a destroyed one gets another key (a hash table that still holds the dead one does not compare them), and a handover keeps the key: sameLeaf.) */
FIRE_FN uintptr_t leafKey(Value v) {
#ifdef FIRE_SLOTS
    FireGen gen = FIRE_VGEN(v);
    if (slotInTable(FIRE_VSLOT(v))) {
        FireGen born = slotBornGet(FIRE_VSLOT(v));
        if (((gen - born) & FIRE_GEN_MASK) <= ((slotGenGet(FIRE_VSLOT(v)) - born) & FIRE_GEN_MASK)) gen = born;
    }
    return (uintptr_t)v.p ^ ((uintptr_t)gen << 3) ^ ((uintptr_t)FIRE_VSLOT(v) << 19);
#else
    return (uintptr_t)v.p;
#endif
}

/* Is the array or buffer behind this value still alive? (On a fire thread, for an object or array of the shared domain: it takes the read side of the
 * globals' lock first - a value it sees alive stays so, and its memory with it, until the thread's next safe point: see slotDomGet.) */
#ifdef FIRE_SLOT_DOM
/* (a value of the domain: out of line - leafAlive stays a leaf of a few instructions) */
FIRE_COLD FIRE_FN bool leafAliveDom(Value v) {
    if (g_domReader == 1) domReadEnter();
    return slotGenGet(FIRE_VSLOT(v)) == FIRE_VGEN(v);
}
#endif
FIRE_FN bool leafAlive(Value v) {
#ifdef FIRE_UNCHECKED
    (void)v;
    return true;
#else
#ifdef FIRE_SLOT_DOM
    {
        /* (the entry once: its mark and its generation are then two loads side by side - the generation after the mark, see slotDomGet) */
        SlotEntry* e = &slotEntry(FIRE_VSLOT(v));
        if (FIRE_UNLIKELY(slotEntryDomGet(e))) return leafAliveDom(v);
        return FIRE_LIKELY(slotEntryGenGet(e) == FIRE_VGEN(v));
    }
#else
    return FIRE_LIKELY(slotGenGet(FIRE_VSLOT(v)) == FIRE_VGEN(v));
#endif
#endif
}
/* `x is alive` (SPEC 6, bytecode IsFrom 4): false for undefined and for a destroyed (or handed-over) object, array or buffer, true for every other value - one
 * load and compare of the generation, like leafAlive (in `#performance` natively leafAlive is true: there only undefined is false). */
FIRE_FN bool fireIsAlive(Value v) {
    if (v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer) return leafAlive(v);
    return v.kind != K_Undefined;
}
/* A dead Value of an object, array or buffer that still lives - in a fire thread it was handed over to (`fire handover`, handOverAll): the sender's reference
 * from before the handover. (A destroyed one is false.) */
FIRE_FN bool handedOverRef(Value v) {
#ifdef FIRE_UNCHECKED
    (void)v;
    return false;
#else
    FireGen born;
    if ((v.kind != K_Class && v.kind != K_Array && v.kind != K_Buffer) || !slotInTable(FIRE_VSLOT(v))) return false;
    born = slotBornGet(FIRE_VSLOT(v));
    return ((FIRE_VGEN(v) - born) & FIRE_GEN_MASK) < ((slotGenGet(FIRE_VSLOT(v)) - born) & FIRE_GEN_MASK);
#endif
}

FIRE_FN Value StrV(const Str* s) { Value r; r.kind = K_String; FIRE_PAD0(r) r.reserved = 0; r.unit = 0; r.p = s; return r; }
FIRE_FN Value ArrV(Arr* a) { Value r; r.kind = K_Array; FIRE_PAD0(r) leafSet(&r, &a->h); return r; }
FIRE_FN Value BufV(Buf* b) { Value r; r.kind = K_Buffer; FIRE_PAD0(r) leafSet(&r, &b->h); return r; }

FIRE_FN bool isRef(Value v) { return ((0x50u >> v.kind) & 1u) != 0; }  /* String, Lambda (counted values) */
#ifdef FIRE_UNOPT_MACROS
#define isRef(v) ((((0x50u) >> (v).kind) & 1u) != 0)
#endif
FIRE_FN Ref* refOf(Value v) { return (Ref*)v.p; }
FIRE_FN const Str* strOf(Value v) { return (const Str*)v.p; }
FIRE_FN Arr* arrOf(Value v) { return (Arr*)leafOf(v); }
#ifdef FIRE_UNOPT_MACROS
#define arrOf(v) ((Arr*)leafOf(v))
#endif
/* An element of a buffer, read or written in place (the generated code, arrayGet/arraySet, ptrRead/ptrWrite). Plain C - a buffer of the shared domain is
 * shared memory without any guarantee between threads (docs/language/15-threads-and-actors.md "Global buffers: shared memory"). Under ThreadSanitizer
 * without the GIL they are relaxed atomic operations: they compile to the same loads and stores, and they tell the sanitizer that such a race is
 * intended - its reports stay for the races that are bugs. */
#if defined(__clang__) && defined(__has_feature)
#if __has_feature(thread_sanitizer) && !defined(FIRE_TSAN)
#define FIRE_TSAN 1
#endif
#endif
#if defined(FIRE_NO_GIL) && (defined(__SANITIZE_THREAD__) || defined(FIRE_TSAN))
#define FIRE_BUF_LD(p) __atomic_load_n((p), __ATOMIC_RELAXED)
#define FIRE_BUF_ST(p, x) __atomic_store_n((p), (x), __ATOMIC_RELAXED)
#else
#define FIRE_BUF_LD(p) (*(p))
#define FIRE_BUF_ST(p, x) ((void)(*(p) = (x)))
#endif
/* The bytes of an element of a buffer of machine words: the width of `word` - sizeof(FireWord) in a native build; in the VM (FIRE_WORD_DYNAMIC, a word kept
 * in 64 bits) the width of the program it runs, 2, 4 or 8 bytes, so a word buffer has the size and the bytes of the native build of that target (and of the
 * C# VM: width/8) - `ToLittleEndian`, `ToString`, JSON see the same bytes. */
#if defined(FIRE_WORD_DYNAMIC)
#define FIRE_WORD_ELEM ((uint8_t)(FIRE_WORD_BITS / 8))
FIRE_FN uint64_t bufWordGet(Buf* b, uint32_t i) {
    if (b->elem == 2) return (uint64_t)FIRE_BUF_LD(&((uint16_t*)(void*)b->data)[i]);
    if (b->elem == 4) return (uint64_t)FIRE_BUF_LD(&((uint32_t*)(void*)b->data)[i]);
    return (uint64_t)FIRE_BUF_LD(&((uint64_t*)(void*)b->data)[i]);
}
FIRE_FN void bufWordSet(Buf* b, uint32_t i, uint64_t w) {
    if (b->elem == 2) FIRE_BUF_ST(&((uint16_t*)(void*)b->data)[i], (uint16_t)w);
    else if (b->elem == 4) FIRE_BUF_ST(&((uint32_t*)(void*)b->data)[i], (uint32_t)w);
    else FIRE_BUF_ST(&((uint64_t*)(void*)b->data)[i], w);
}
#else
#define FIRE_WORD_ELEM ((uint8_t)sizeof(FireWord))
FIRE_FN uint64_t bufWordGet(Buf* b, uint32_t i) { return (uint64_t)FIRE_BUF_LD(&bufWords(b)[i]); }
FIRE_FN void bufWordSet(Buf* b, uint32_t i, uint64_t w) { FIRE_BUF_ST(&bufWords(b)[i], (FireWord)w); }
#endif
/* (no FIRE_DOM_TOUCH: a buffer of the shared domain is shared memory - its elements are read and written without the lock of the globals, by any thread;
 * its memory lives on until no thread can be in an access any more - see "Global buffers" at bufRetire) */
FIRE_FN Buf* bufOf(Value v) { return (Buf*)v.p; }
FIRE_FN Lam* lamOf(Value v) { return (Lam*)v.p; }
#ifdef FIRE_UNOPT_MACROS
#define lamOf(v) ((Lam*)(v).p)
#endif
FIRE_FN Value LamV(Lam* l) { Value r; r.kind = K_Lambda; FIRE_PAD0(r) r.reserved = 0; r.unit = 0; r.p = l; return r; }

FIRE_FN void freeRef(Ref* r);

#ifdef FIRE_STR_CROSS
#if defined(__GNUC__) || defined(__clang__)
#define FIRE_RC_INC(r) __atomic_fetch_add(&(r)->rc, 1u, __ATOMIC_RELAXED)
#define FIRE_RC_DEC(r) (__atomic_sub_fetch(&(r)->rc, 1u, __ATOMIC_ACQ_REL))
#else
#define FIRE_RC_INC(r) fire_atomic_add((fire_atomic32*)&(r)->rc, 1u)
#define FIRE_RC_DEC(r) (fire_atomic_addAcqRel((fire_atomic32*)&(r)->rc, (uint32_t)-1) - 1u)
#endif
/* (a count of a string of the global scope: atomic) */
FIRE_COLD FIRE_FN void retainShared(Ref* r) { FIRE_RC_INC(r); }
FIRE_COLD FIRE_FN void releaseShared(Ref* r) { if (FIRE_RC_DEC(r) == 0) freeRef(r); }
#define FIRE_REF_SHARED(r) FIRE_UNLIKELY((r)->type & R_SHARED)
#else
#define FIRE_REF_SHARED(r) 0
#define retainShared(r) ((void)(r))
#define releaseShared(r) ((void)(r))
#endif
FIRE_FN void retain(Value v) {
    if (isRef(v)) {
        Ref* r = refOf(v);
        if (FIRE_REF_SHARED(r)) retainShared(r);   /* (first: a shared count is never immortal, and read only atomically) */
        else if (r->rc != IMMORTAL) r->rc++;
    }
}
FIRE_FN void release(Value v) {
    if (isRef(v)) {
        Ref* r = refOf(v);
        if (FIRE_REF_SHARED(r)) releaseShared(r);
        else if (r->rc != IMMORTAL && --r->rc == 0) freeRef(r);
    }
}
/* retain/release where the generated code and the fast paths of arrays count: the test for "a string or lambda" (a shift and a mask) at the call site, the counting
 * itself out of line - nearly every Value that passes is a number, and a call for nothing is most of what these cost. */
FIRE_NOINLINE FIRE_FN void retainCounted(Value v) { retain(v); }
FIRE_NOINLINE FIRE_FN void releaseCounted(Value v) { release(v); }
/* (FIRE_UNOPT_MACROS: TinyCC inlines nothing, not even FIRE_ALWAYS_INLINE - there the test is a macro; the expression is the one of the function. The argument is
 * evaluated twice: every caller gives a name or an element.) */
#define FIRE_RETAINQ_(v) (isRef(v) ? retainCounted(v) : (void)0)
#define FIRE_RELEASEQ_(v) (isRef(v) ? releaseCounted(v) : (void)0)
FIRE_ALWAYS_INLINE FIRE_FN void retainQ(Value v) { FIRE_RETAINQ_(v); }
FIRE_ALWAYS_INLINE FIRE_FN void releaseQ(Value v) { FIRE_RELEASEQ_(v); }
#ifdef FIRE_UNOPT_MACROS
#define retainQ(v) FIRE_RETAINQ_(v)
#define releaseQ(v) FIRE_RELEASEQ_(v)
#endif
#ifdef FIRE_STR_CROSS
/* A string or lambda that goes into the shared domain (a global, a static field, a field or an element of the global scope's objects and arrays, once there
 * is a fire thread): fire threads may count it from now on - its counts are atomic (R_SHARED). Set by whoever writes the domain: the main program, or a
 * thread in a section - nobody else counts it at that moment. A lambda's captures go with it. */
extern FIRE_RT_DATA bool g_domainOn;
FIRE_COLD FIRE_FN void refShareSlow(Ref* r) {
    r->type |= R_SHARED;
    if (R_KIND(r) == R_Lam) {
        Lam* l = (Lam*)r;
        uint32_t c;
        for (c = 0; c < l->ncaps; c++) {
            Value x = ((Value*)((char*)l + FIRE_HDR(Lam)))[c];
            if (isRef(x) && refOf(x)->rc != IMMORTAL && !(refOf(x)->type & R_SHARED)) refShareSlow(refOf(x));
        }
    }
}
FIRE_FN void refShare(Value v) { if (isRef(v) && !(refOf(v)->type & R_SHARED) && refOf(v)->rc != IMMORTAL) refShareSlow(refOf(v)); }
#define FIRE_DOM_SHARE(v) do { if (FIRE_UNLIKELY(g_domainOn)) refShare(v); } while (0)
#define FIRE_DOM_STORE(h, v) do { if (FIRE_UNLIKELY(((const Owned*)(h))->flags & 64)) refShare(v); } while (0)
#else
#define refShare(v) ((void)0)
#define FIRE_DOM_SHARE(v) ((void)0)
#define FIRE_DOM_STORE(h, v) ((void)0)
#endif

FIRE_COLD FIRE_FN void poolGrow(void) {
    uint32_t cap = g_pool.cap ? g_pool.cap * 2 : 256;
    Ref** items = (Ref**)fire_realloc(g_pool.items, cap * sizeof(Ref*));
    if (!items) outOfMemory();
    g_pool.items = items;
    g_pool.cap = cap;
}
FIRE_FN void poolPush(Ref* r) {
    if (FIRE_UNLIKELY(g_pool.top == g_pool.cap)) poolGrow();
    g_pool.items[g_pool.top++] = r;
}
FIRE_FN uint32_t poolMark(void) { return g_pool.top; }
#ifdef FIRE_UNOPT_MACROS
#define poolMark() (g_pool.top)
#endif
FIRE_FN void poolRelease(uint32_t mark) {
    while (g_pool.top > mark) {
        Ref* r = g_pool.items[--g_pool.top];
        if (FIRE_REF_SHARED(r)) releaseShared(r);
        else if (--r->rc == 0) freeRef(r);
    }
}
#ifdef FIRE_THREADS
/* (FIRE_DOM_TAKE: a count of this thread's own of a string or lambda it read out of the shared domain, with the read side in the hand. Without the GIL
 * a value that is not counted atomically is a constant or not the domain's - nothing to take; with the GIL every count is the GIL's.) */
FIRE_COLD FIRE_FN void domTake(Value v) {
    Ref* r = refOf(v);
#ifdef FIRE_STR_CROSS
    if (r->type & R_SHARED) { FIRE_RC_INC(r); poolPush(r); }
#else
    if (r->rc != IMMORTAL) { r->rc++; poolPush(r); }
#endif
}
#endif

/* ---- Pointers into arrays and buffers (K_PtrByte, K_PtrElem; see "`ref` parameters"): the address of the element in the payload, the slot and the
 * generation of the array or buffer in the head - nothing counted, nothing on the heap. */
/* The address of the element (K_PtrByte, K_PtrElem). */
FIRE_FN void* ptrAddr(Value p) {
    return (void*)p.p;
}
/* The slot of its array or buffer. */
FIRE_FN uint32_t ptrSlot(Value p) {
    return p.unit;
}
/* A condition that only the checked modes look at. */
#ifdef FIRE_UNCHECKED
#define FIRE_UNCHECKED_OR(c) 1
#else
#define FIRE_UNCHECKED_OR(c) (c)
#endif
/* A pointer of kind `kind` to `addr` in the array or buffer `h`. */
FIRE_FN Value leafPtrV(uint8_t kind, void* addr, const Owned* h) {
    Value r;
    r.kind = kind; FIRE_PAD0(r)
    r.reserved = h->gen;
    r.unit = h->slot;
    r.p = addr;
    return r;
}
/* The same pointer, `bytes` further. */
FIRE_FN Value leafPtrMove(Value p, intptr_t bytes) {
    p.p = (const void*)((uintptr_t)p.p + (uintptr_t)bytes);
    return p;
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Arithmetic. Fast path: both numeric with the same unit. Different units (conversion, unit algebra: SPEC 3) go through the slow paths.
 * --------------------------------------------------------------------------------------------------------------------- */
/* NOTE: every function takes its Values BY VALUE, never through a pointer (and the slow paths only the operand kinds). A pointer to a local that reaches a call
 * that is not inlined makes the local "escape", and the compiler then keeps it - and, since the generated code reuses its stack temporaries s0..sN, all of
 * them - in memory for the whole function instead of in registers. That alone made generated loops ~10x slower. */
FIRE_FN const char* coerceKindName(uint8_t kind);
/* The VM's catchable ArgumentException for a value of the wrong kind (a call of something that is no lambda, `throw 5`, `delete 5`, ...): `format` holds one
 * %s, the kind as the VM names it. Returns undefined - the exception unwinds (the generated code checks after the call). */
FIRE_COLD FIRE_FN Value kindError(const char* format, uint8_t kind) {
    char text[200];
    snprintf(text, sizeof text, format, coerceKindName(kind));
    return fireError("ArgumentException", text);
}
/* An operand of an operator that has no meaning for it: a destroyed object (its operator overload is not known any more - `dead < other` in a Sort),
 * array or buffer is the DestroyedException, like any other use (SPEC 2.3), not the ArgumentException of its kind. True: thrown. */
FIRE_COLD FIRE_FN bool deadOperandError(Value a, Value b) {
    if ((a.kind == K_Class || a.kind == K_Array || a.kind == K_Buffer) && !leafAlive(a)) { destroyedError(a); return true; }
    if ((b.kind == K_Class || b.kind == K_Array || b.kind == K_Buffer) && !leafAlive(b)) { destroyedError(b); return true; }
    return false;
}
/* An operand of an arithmetic operator that is no number (`undefined * 2`, `-"a"`): the ArgumentException of the VM (Value.RequireNumeric) - the first operand
 * that is no number is named. */
FIRE_COLD FIRE_FN Value opFailed(Value a, Value b) {
    char text[80];
    if (deadOperandError(a, b)) return Undef();
    snprintf(text, sizeof text, "Type %s is not numeric.", coerceKindName(!(a.kind == K_Int || a.kind == K_Float) ? a.kind : b.kind));
    fireError("ArgumentException", text);
    return Undef();   /* (the generated code tests for undefined, then for the unwinding flag) */
}
/* An operand of `& | # << >> ~` that is no int: `'&' expects int, not Float.` */
FIRE_COLD FIRE_FN Value intOpFailed(const char* op, Value a, Value b) {
    char text[80];
    snprintf(text, sizeof text, "'%s' expects int, not %s.", op, coerceKindName(a.kind != K_Int ? a.kind : b.kind));
    fireError("ArgumentException", text);
    return Undef();
}

typedef struct VPair { Value a, b; } VPair;
FIRE_FN VPair vpair(Value a, Value b) { VPair p; p.a = a; p.b = b; return p; }

/* Calls a conversion function of a unit (`To`: into the reference unit, `From`: back); false when it threw (the unwinding flag is set) or gave no number. */
FIRE_COLD FIRE_FN bool unitCallConv(uint32_t u, bool to, double v, double* out, bool plain) {
    Value r = (to ? g_unitTo : g_unitFrom)[plain ? g_ud[u].ulconv : g_ud[u].conv](Float((Real)v));
    char text[160];
    if (g_unwind.active) return false;
    if (r.kind == K_Int) { *out = (double)r.i; return true; }
    if (r.kind == K_Float) { *out = (double)r.f; return true; }
    snprintf(text, sizeof text, "The conversion of '%s' must give a number, not a value of type '%s'.", g_ud[u].name, coerceKindName(r.kind));
    fireError("ArgumentException", text);
    return false;
}
/* Unit.Convert: a number in `from` converted into `to` (the same dimension) - by the factor for units that are only one, else through the reference units:
 * to(value) * scale + offset is the base value, and back (the factor and the shift without rounding error, a result next to 0 is 0). False: a conversion
 * function threw. */
typedef struct fire_ConvEntry { uint32_t from, to; double factor, shift; } fire_ConvEntry;
FIRE_COLD FIRE_FN bool unitConvert(double v, uint32_t from, uint32_t to, double* out) {
    FIRE_TLS_CACHE(fire_ConvEntry, cache, 16);
    fire_ConvEntry* e;
    double x, scaled, y;
    if (from == to) { *out = v; return true; }
    if (unitLinear(from) && unitLinear(to)) { *out = v * unitFactor(from, to); return true; }
    if (!unitCompatible(from, to)) { unitConflict(from, to); return false; }
    e = &cache[(from * 31u + to) & FIRE_TLS_CACHE_MASK(16)];
    if (!(e->from == from && e->to == to && e->factor != 0)) {
        double shift = (g_ud[from].offset - g_ud[to].offset) / g_ud[to].scale;
        e->from = from; e->to = to;
        e->factor = unitNiceFactor(g_ud[from].scale / g_ud[to].scale);
        e->shift = shift == 0 ? 0 : unitNiceFactor(shift);
    }
    x = v;
    if (g_ud[from].conv >= 0 && !unitCallConv(from, true, v, &x, false)) return false;
    scaled = x * e->factor;
    y = scaled + e->shift;
    if (fabs(y) <= 1e-12 * fmax(fabs(scaled), fabs(e->shift))) y = 0;   /* (32F is 0C, not 5.7E-14C) */
    if (g_ud[to].conv >= 0) return unitCallConv(to, false, y, out, false);
    *out = y;
    return true;
}
/* Unit.ToBase: the number in the base unit (`20C` is 293.15) - for `x:unitless`. */
FIRE_COLD FIRE_FN bool unitToBase(double v, uint32_t u, double* out) {
    double x = v;
    if (g_ud[u].ulconv >= 0) return unitCallConv(u, true, v, out, true);   /* a unit that becomes a plain number (dB) */
    if (g_ud[u].conv >= 0 && !unitCallConv(u, true, v, &x, false)) return false;
    *out = x * g_ud[u].scale + g_ud[u].offset;
    return true;
}

/* (a value a rounding error away from a whole number is that number: 1ft is 11.999999999999998in by the factors - Value.SnapWhole) */
FIRE_FN double fire_snapWhole(double x) { double r = round(x); return fabs(x - r) <= 1e-9 * fmax(1.0, fabs(x)) ? r : trunc(x); }

/* Value.AlignUnits: operands of the same dimension but a different scale (`500mm + 2m`) are converted implicitly - two ints stay ints (the finer unit is the
 * target while the converted value does not overflow, else the coarser one and the fraction is cut off), a float operand makes the right one a float in the
 * unit of the left. */
FIRE_COLD FIRE_FN VPair alignUnits(Value a, Value b) {
    uint32_t ua = a.unit, ub = b.unit;
    double factor;
    if (unitEq(ua, ub)) return vpair(a, b);
    if (!unitCompatible(ua, ub)) { unitConflict(ua, ub); return vpair(Undef(), Undef()); }   /* (thrown: the callers give undefined) */
    if (!unitLinear(ua) || !unitLinear(ub)) {
        /* an offset or conversion functions: the right operand goes into the unit of the left one (`20C + 9F`) */
        double converted;
        if (!unitConvert(b.kind == K_Int ? (double)b.i : (double)b.f, ub, ua, &converted)) return vpair(Undef(), Undef());
        b = a.kind == K_Int && b.kind == K_Int ? IntOp1((int64_t)nearbyint(converted), ua, b) : Float((Real)converted, ua);
        return vpair(a, b);
    }
    if (a.kind == K_Int && b.kind == K_Int) {
        bool aIsFine = g_ud[ua].scale <= g_ud[ub].scale;
        Value* fine = aIsFine ? &a : &b;
        Value* coarse = aIsFine ? &b : &a;
        uint32_t uFine = aIsFine ? ua : ub, uCoarse = aIsFine ? ub : ua;
        double up = (double)coarse->i * unitFactor(uCoarse, uFine);
        if (up >= -9.2e18 && up <= 9.2e18) *coarse = IntOp1((int64_t)fire_snapWhole(up), uFine, *coarse);
        else *fine = IntOp1((int64_t)fire_snapWhole((double)fine->i * unitFactor(uFine, uCoarse)), uCoarse, *fine);
        return vpair(a, b);
    }
    factor = unitFactor(ub, ua);
    b = Float((Real)((b.kind == K_Int ? (double)b.i : (double)b.f) * factor), ua);
    return vpair(a, b);
}

FIRE_COLD FIRE_FN Value addUnits(Value a, Value b) {
    VPair p = alignUnits(a, b);
    if (FIRE_UNLIKELY(p.a.kind == K_Undefined)) return Undef();
    if (p.a.kind == K_Int && p.b.kind == K_Int) return IntOp((int64_t)((uint64_t)p.a.i + (uint64_t)p.b.i), p.a.unit, p.a, p.b);
    return Float(toR(p.a) + toR(p.b), p.a.unit);
}
FIRE_COLD FIRE_FN Value subUnits(Value a, Value b) {
    VPair p = alignUnits(a, b);
    if (FIRE_UNLIKELY(p.a.kind == K_Undefined)) return Undef();
    if (p.a.kind == K_Int && p.b.kind == K_Int) return IntOp((int64_t)((uint64_t)p.a.i - (uint64_t)p.b.i), p.a.unit, p.a, p.b);
    return Float(toR(p.a) - toR(p.b), p.a.unit);
}
FIRE_COLD FIRE_FN Value modUnits(Value a, Value b) {
    VPair p = alignUnits(a, b);
    if (FIRE_UNLIKELY(p.a.kind == K_Undefined)) return Undef();
    if (p.a.kind == K_Int && p.b.kind == K_Int) {
        if (FIRE_UNLIKELY(p.b.i == 0)) return divideByZero();
        if (FIRE_UNLIKELY(p.b.i == -1)) return IntOp(0, p.a.unit, p.a, p.b);
        return IntOp(p.a.i % p.b.i, p.a.unit, p.a, p.b);
    }
    return Float(fmod(toR(p.a), toR(p.b)), p.a.unit);
}
/* A product or quotient whose units cancel but leave a factor (`5cm / 1mm` is 50): like Value.FoldScale of the VM. */
FIRE_COLD FIRE_FN Value foldScale(Value a, Value b, double scale, bool divide) {
    Real r;
    scale = unitNiceFactor(scale);
    if (a.kind == K_Int && b.kind == K_Int) {
        int64_t x = a.i, y = b.i;
        double inv;
        if (scale >= 1 && scale == floor(scale) && scale < 9.2e18) {
            uint64_t s = (uint64_t)scale;
            int64_t xs;
            if (!divide) return IntOp((int64_t)((uint64_t)x * (uint64_t)y * s), 0, a, b);
            if (FIRE_UNLIKELY(y == 0)) return divideByZero();
            xs = (int64_t)((uint64_t)x * s);
            if (FIRE_UNLIKELY(y == -1)) return IntOp((int64_t)(0 - (uint64_t)xs), 0, a, b);
            return IntOp(xs / y, 0, a, b);
        }
        inv = unitNiceFactor(1.0 / scale);
        if (inv >= 1 && inv == floor(inv) && inv < 9.2e18) {
            uint64_t s = (uint64_t)inv;
            int64_t d;
            if (!divide) return IntOp((int64_t)((uint64_t)x * (uint64_t)y) / (int64_t)s, 0, a, b);
            d = (int64_t)((uint64_t)y * s);
            if (FIRE_UNLIKELY(d == 0)) return divideByZero();
            if (FIRE_UNLIKELY(d == -1)) return IntOp((int64_t)(0 - (uint64_t)x), 0, a, b);
            return IntOp(x / d, 0, a, b);
        }
    }
    r = divide ? toR(a) / toR(b) : toR(a) * toR(b);
    return Float((Real)(r * scale));
}
/* A value of a unit that becomes a plain number (dB) in a product or quotient: that number; false when its function threw. */
FIRE_COLD FIRE_FN bool unitPlain(Value* v) {
    double x;
    if (g_ud[v->unit].ulconv < 0) return true;
    if (!unitCallConv(v->unit, true, v->kind == K_Int ? (double)v->i : (double)v->f, &x, true)) return false;
    *v = Float((Real)x);
    return true;
}
FIRE_COLD FIRE_FN Value mulUnits(Value a, Value b) {
    uint32_t u;
    if (FIRE_UNLIKELY(g_ud[a.unit].ulconv >= 0 || g_ud[b.unit].ulconv >= 0)) {
        if (!unitPlain(&a) || !unitPlain(&b)) return Undef();
        if (a.unit == 0 && b.unit == 0) return Float(toR(a) * toR(b));
    }
    u = unitMul(a.unit, b.unit);
    if (FIRE_UNLIKELY(unitIsUnitless(u) && g_ud[u].scale != 1.0)) return foldScale(a, b, g_ud[u].scale, false);
    if (a.kind == K_Int && b.kind == K_Int) return IntOp((int64_t)((uint64_t)a.i * (uint64_t)b.i), u, a, b);
    return Float(toR(a) * toR(b), u);
}
FIRE_COLD FIRE_FN Value divUnits(Value a, Value b) {
    uint32_t u;
    if (FIRE_UNLIKELY(g_ud[a.unit].ulconv >= 0 || g_ud[b.unit].ulconv >= 0)) {
        if (!unitPlain(&a) || !unitPlain(&b)) return Undef();
        if (a.unit == 0 && b.unit == 0) return Float(toR(a) / toR(b));
    }
    u = unitDiv(a.unit, b.unit);
    if (FIRE_UNLIKELY(unitIsUnitless(u) && g_ud[u].scale != 1.0)) return foldScale(a, b, g_ud[u].scale, true);
    if (a.kind == K_Int && b.kind == K_Int) {
        if (FIRE_UNLIKELY(b.i == 0)) return divideByZero();
        if (FIRE_UNLIKELY(b.i == -1)) return IntOp((int64_t)(0 - (uint64_t)a.i), u, a, b);
        return IntOp(a.i / b.i, u, a, b);
    }
    return Float(toR(a) / toR(b), u);
}

/* `p + n` / `p - n` for a pointer: "n elements further" (SPEC 8.3). A pointer to a variable or a field is a pointer into an array with one element (the offset
 * is kept in `unit`); a pointer to an element of an array or a buffer (`ref a[i]`) moves along the elements. Using a pointer outside its range is an
 * IndexOutOfBoundsException (see ptrValid). */
FIRE_FN Value ptrOffset(Value p, int64_t n) {
    Value r = p;
    if (n == 0) return p;
    if (p.kind == K_PtrVar) r.unit = (uint32_t)(FIRE_UNIT_OFFSET(p) + (int32_t)n);
    else if (p.kind == K_PtrField) r.reserved = (uint16_t)((int16_t)p.reserved + (int16_t)n);   /* a variable or a field: an "array" with one element, the offset travels in `unit` */
    else r = leafPtrMove(p, (intptr_t)n * (p.kind == K_PtrByte ? 1 : (intptr_t)sizeof(Value)));
    return r;
}

/* ---- Words (SPEC 8.10; the VM: Value.WordOp): when one operand is a word, the operation is one on words - the other operand (an int, a char) is taken as a
 * word (cut to the width, two's complement), the result is a word cut to the width (it wraps); division, modulo, comparison and `>>` are unsigned; a shift
 * by the width or more gives 0. A float operand makes it a float operation (the word as its unsigned value). An int with a unit does not go with a word (raw
 * data): a UnitMismatchException. */
enum { W_ADD, W_SUB, W_MUL, W_DIV, W_MOD, W_POW, W_AND, W_OR, W_XOR, W_SHL, W_SHR };
FIRE_FN uint64_t wordBits(Value v) { return (uint64_t)v.w; }
/* The unsigned value of a word as a number of the program (a float32 with `#floatwidth 32`). */
FIRE_FN Real wordReal(Value v) { return (Real)(uint64_t)v.w; }
/* An operand of a word operation as a word; false when it is none (thrown). */
FIRE_COLD FIRE_FN bool wordOperand(Value v, int op, uint64_t* out) {
    char text[80];
    switch (v.kind) {
        case K_Word: *out = (uint64_t)v.w; return true;
        case K_Int:
            if (FIRE_UNLIKELY(!unitIsUnitless(v.unit))) { unitConflict(0, v.unit); return false; }
            *out = (uint64_t)(int64_t)v.i & FIRE_WORD_MASK; return true;
        case K_Char: *out = (uint64_t)v.i & FIRE_WORD_MASK; return true;
        default:
            if (op <= W_POW || op < 0) snprintf(text, sizeof text, "Type %s is not numeric.", coerceKindName(v.kind));
            else {
                static const char* const syms[] = {"+", "-", "*", "/", "%", "^", "&", "|", "#", "<<", ">>"};
                snprintf(text, sizeof text, "'%s' expects int, not %s.", syms[op], coerceKindName(v.kind));
            }
            fireError("ArgumentException", text);
            return false;
    }
}
FIRE_FN Value add(Value a, Value b);
FIRE_FN Value sub(Value a, Value b);
FIRE_FN Value mul(Value a, Value b);
FIRE_FN Value divide(Value a, Value b);
FIRE_FN Value modulo(Value a, Value b);
FIRE_FN Value power(Value a, Value b);
FIRE_COLD FIRE_FN Value wordOp(int op, Value a, Value b) {
    uint64_t x, y, r;
    if ((a.kind == K_Float || b.kind == K_Float) && op <= W_POW) {
        /* with a float: a float operation (the word as its unsigned value, without a unit) */
        if (a.kind == K_Word) a = Float(wordReal(a));
        if (b.kind == K_Word) b = Float(wordReal(b));
        switch ((int)op) {
            case W_ADD: return add(a, b);
            case W_SUB: return sub(a, b);
            case W_MUL: return mul(a, b);
            case W_DIV: return divide(a, b);
            case W_MOD: return modulo(a, b);
            default: return power(a, b);
        }
    }
    if (op == W_POW && b.kind == K_Int && b.i < 0 && a.kind == K_Word) return Float((Real)pow((double)(uint64_t)a.w, (double)b.i));   /* (a negative exponent: like int ^ int) */
    if (!wordOperand(a, op, &x) || !wordOperand(b, op, &y)) return Undef();
    switch ((int)op) {
        case W_ADD: r = x + y; break;
        case W_SUB: r = x - y; break;
        case W_MUL: r = x * y; break;
        case W_DIV: if (FIRE_UNLIKELY(y == 0)) return divideByZero(); r = x / y; break;
        case W_MOD: if (FIRE_UNLIKELY(y == 0)) return divideByZero(); r = x % y; break;
        case W_POW: {
            uint64_t e = y, f = x;
            r = 1;
            for (; e != 0; e >>= 1) { if (e & 1) r *= f; f *= f; }
            break;
        }
        case W_AND: r = x & y; break;
        case W_OR: r = x | y; break;
        case W_XOR: r = x ^ y; break;
        case W_SHL: r = y >= FIRE_WORD_BITS ? 0 : x << y; break;
        default: r = y >= FIRE_WORD_BITS ? 0 : x >> y; break;
    }
    return WordV(r);
}
/* A comparison with a word on one side: unsigned (an int taken as a word), with a float by value; -1, 0, 1 (2: thrown). */
FIRE_COLD FIRE_FN int wordCompare(Value a, Value b) {
    uint64_t x, y;
    if (a.kind == K_Float || b.kind == K_Float) {
        Real p = a.kind == K_Word ? wordReal(a) : toR(a), q = b.kind == K_Word ? wordReal(b) : toR(b);
        if (b.kind == K_Float && !unitIsUnitless(b.unit)) { unitConflict(0, b.unit); return 2; }
        if (a.kind == K_Float && !unitIsUnitless(a.unit)) { unitConflict(0, a.unit); return 2; }
        if (p < q) return -1;
        if (p > q) return 1;
        if (p == q) return 0;
        if (isnan(p)) return isnan(q) ? 0 : -1;
        return 1;
    }
    if (!wordOperand(a, -1, &x) || !wordOperand(b, -1, &y)) return 2;
    return x < y ? -1 : (x > y ? 1 : 0);
}
/* A float as the bits of a word (Value.DoubleToWordBits): rounded half to even; NaN is 0; below -2^63 it is -2^63, from 2^64 on all ones. */
FIRE_FN uint64_t wordOfReal(double f) {
    double r;
    if (isnan(f)) return 0;
    r = nearbyint(f);
    if (r >= 18446744073709551616.0) return ~0ull;
    if (r >= 9223372036854775808.0) return (uint64_t)r;
    if (r <= -9223372036854775808.0) return 0x8000000000000000ull;
    return (uint64_t)(int64_t)r;
}

/* A char in arithmetic, the order and the bit operators is its code, an int (SPEC 1.1; DECISIONS Nachtrag 14.12.2026 (4)): `'a' + 1` is 98, `c < 100`
 * compares the code, `c & 0x1F` takes its bits. FIRE_BOOL_NUMBER (the decision the owner still confirms; the type checker's TC_BOOL_IS_NUMBER says the
 * same): 1 - a bool is its number there too (true 1, false 0); 0 - it is one only with `b!int`. True when an operand became its int (the other one is a
 * number, a word or such an operand: `'a' + "b"` stays text, `'a' * [1]` the error of the operation). */
#ifndef FIRE_BOOL_NUMBER
#define FIRE_BOOL_NUMBER 0
#endif
FIRE_FN bool fire_codeOperand(Value v) { return v.kind == K_Char || (FIRE_BOOL_NUMBER && v.kind == K_Bool); }
FIRE_COLD FIRE_FN bool charOperands(Value* a, Value* b) {
    bool ca = fire_codeOperand(*a), cb = fire_codeOperand(*b);
    if (!ca && !cb) return false;
    if (!(ca || isNumeric(*a) || a->kind == K_Word) || !(cb || isNumeric(*b) || b->kind == K_Word)) return false;
    if (ca) *a = Int((int64_t)a->i);
    if (cb) *b = Int((int64_t)b->i);
    return true;
}
FIRE_FN Value add(Value a, Value b) {
    if (isPtr(a) && b.kind == K_Int) return ptrOffset(a, b.i);
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (a.kind == K_Int && b.kind == K_Int) return IntOp((int64_t)((uint64_t)a.i + (uint64_t)b.i), a.unit, a, b);
        if (isNumeric(a) && isNumeric(b)) return Float(toR(a) + toR(b), a.unit);
    } else if (isNumeric(a) && isNumeric(b)) return addUnits(a, b);
    if (a.kind == K_Word || b.kind == K_Word) return wordOp(W_ADD, a, b);
    if (charOperands(&a, &b)) return add(a, b);
    return opFailed(a, b);
}
FIRE_FN Value ptrDiff(Value a, Value b);
FIRE_FN Value sub(Value a, Value b) {
    if (isPtr(a) && b.kind == K_Int) return ptrOffset(a, -b.i);
    if (isPtr(a) && isPtr(b)) return ptrDiff(a, b);
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (a.kind == K_Int && b.kind == K_Int) return IntOp((int64_t)((uint64_t)a.i - (uint64_t)b.i), a.unit, a, b);
        if (isNumeric(a) && isNumeric(b)) return Float(toR(a) - toR(b), a.unit);
    } else if (isNumeric(a) && isNumeric(b)) return subUnits(a, b);
    if (a.kind == K_Word || b.kind == K_Word) return wordOp(W_SUB, a, b);
    if (charOperands(&a, &b)) return sub(a, b);
    return opFailed(a, b);
}
FIRE_FN Value mul(Value a, Value b) {
    if (FIRE_LIKELY(a.unit == 0 && b.unit == 0)) {
        if (a.kind == K_Int && b.kind == K_Int) return IntOp((int64_t)((uint64_t)a.i * (uint64_t)b.i), 0, a, b);
        if (isNumeric(a) && isNumeric(b)) return Float(toR(a) * toR(b));
    } else if (isNumeric(a) && isNumeric(b)) return mulUnits(a, b);
    if (a.kind == K_Word || b.kind == K_Word) return wordOp(W_MUL, a, b);
    if (charOperands(&a, &b)) return mul(a, b);
    return opFailed(a, b);
}
FIRE_FN Value divide(Value a, Value b) {
    if (FIRE_LIKELY(a.unit == 0 && b.unit == 0)) {
        if (a.kind == K_Int && b.kind == K_Int) {
            if (FIRE_UNLIKELY(b.i == 0)) return divideByZero();
            if (FIRE_UNLIKELY(b.i == -1)) return IntOp((int64_t)(0 - (uint64_t)a.i), 0, a, b);
            return IntOp(a.i / b.i, 0, a, b);
        }
        if (isNumeric(a) && isNumeric(b)) return Float(toR(a) / toR(b));
    } else if (isNumeric(a) && isNumeric(b)) return divUnits(a, b);
    if (a.kind == K_Word || b.kind == K_Word) return wordOp(W_DIV, a, b);
    if (charOperands(&a, &b)) return divide(a, b);
    return opFailed(a, b);
}
FIRE_FN Value modulo(Value a, Value b) {
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (a.kind == K_Int && b.kind == K_Int) {
            if (FIRE_UNLIKELY(b.i == 0)) return divideByZero();
            if (FIRE_UNLIKELY(b.i == -1)) return IntOp(0, a.unit, a, b);
            return IntOp(a.i % b.i, a.unit, a, b);
        }
        if (isNumeric(a) && isNumeric(b)) return Float(fmod(toR(a), toR(b)), a.unit);
    } else if (isNumeric(a) && isNumeric(b)) return modUnits(a, b);
    if (a.kind == K_Word || b.kind == K_Word) return wordOp(W_MOD, a, b);
    if (charOperands(&a, &b)) return modulo(a, b);
    return opFailed(a, b);
}
FIRE_FN int64_t intPower(int64_t b, int64_t e) {
    uint64_t r = 1, x = (uint64_t)b;
    while (e > 0) { if (e & 1) r *= x; e >>= 1; if (e > 0) x *= x; }
    return (int64_t)r;
}
/* `a ^ b` (SPEC 1.1): two ints give the int power (wrapping like `*`; a negative exponent is what `/` of ints gives - 1 for 1, +-1 for -1, 0 otherwise,
 * 0 a DivideByZeroException), anything with a float the float power. The units must be equal. */
FIRE_FN Value power(Value a, Value b) {
    if (FIRE_UNLIKELY(a.kind == K_Word || b.kind == K_Word)) return wordOp(W_POW, a, b);
    if (FIRE_UNLIKELY(!isNumeric(a) || !isNumeric(b))) return charOperands(&a, &b) ? power(a, b) : opFailed(a, b);
    if (FIRE_UNLIKELY(!unitEq(a.unit, b.unit))) { unitConflict(a.unit, b.unit); return Undef(); }
    if (a.kind == K_Int && b.kind == K_Int) {
        if (b.i < 0) {
            if (a.i == 0) return divideByZero();
            return IntOp(a.i == 1 ? 1 : a.i == -1 ? ((b.i & 1) ? -1 : 1) : 0, a.unit, a, b);
        }
        return IntOp(intPower(a.i, b.i), a.unit, a, b);
    }
    return Float((Real)pow((double)toR(a), (double)toR(b)), a.unit);
}
/* `a ^ b` whose target is a float (OpCode.PowerFloat): always the float power, also of two ints (`float f = 2 ^ -1` is 0.5). */
FIRE_FN Value powerF(Value a, Value b) {
    if (FIRE_UNLIKELY(a.kind == K_Word || b.kind == K_Word)) return wordOp(W_POW, a, b);
    if (FIRE_UNLIKELY(!isNumeric(a) || !isNumeric(b))) return charOperands(&a, &b) ? powerF(a, b) : opFailed(a, b);
    if (FIRE_UNLIKELY(!unitEq(a.unit, b.unit))) { unitConflict(a.unit, b.unit); return Undef(); }
    return Float((Real)pow((double)toR(a), (double)toR(b)), a.unit);
}
/* The unit a value carries (only numbers and `undefined` can have one). */
FIRE_FN uint32_t unitOf(Value v) { return (v.kind == K_Int || v.kind == K_Float || v.kind == K_Undefined) ? v.unit : 0; }
/* The step of `x++`/`x--`: the constant 1 in the unit of `target` (`5cm++` is `6cm`). */
FIRE_FN Value stepOf(Value target, Value one) { uint32_t u = unitOf(target); if (u && !unitIsUnitless(u) && (one.kind == K_Int || one.kind == K_Float)) one.unit = u; return one; }

/* `value:unit` - converts a number to another unit of the same dimension (Value.CoerceUnit); ints are rounded half to even. Of another dimension it never
 * fails: the number in its base unit gets the target unit (`5mm:kg` is `0.005kg`, `7:s` is `7s`). */
FIRE_FN Value coerceUnit(Value v, uint32_t target) {
    double factor;
    if (FIRE_UNLIKELY(!(v.kind == K_Int || v.kind == K_Float || v.kind == K_Undefined))) return kindError("Type %s carries no unit and cannot be converted.", v.kind);
    if (unitEq(v.unit, target)) { if (unitSameLabel(v.unit, target)) return v; v.unit = target; return v; }   /* (`1dm^3:l` is `1l`) */
    /* `a:unitless`, and `a:unit` of another dimension: the number in the base unit (the dimension is taken out), labelled with the target unit */
    if (v.kind != K_Undefined && ((unitIsUnitless(target) && !unitIsUnitless(v.unit)) || !unitCompatible(v.unit, target))) {
        double inBase;
        if (!unitToBase(v.kind == K_Int ? (double)v.i : (double)v.f, v.unit, &inBase)) return Undef();
        if (v.kind == K_Int && fabs(inBase) < 9.0e15 && inBase == floor(inBase)) return IntOp1((int64_t)inBase, target, v);
        return Float((Real)inBase, target);
    }
    if (v.kind == K_Undefined) return UndefU(target);
    if (!unitLinear(v.unit) || !unitLinear(target)) {
        double converted;
        if (!unitConvert(v.kind == K_Int ? (double)v.i : (double)v.f, v.unit, target, &converted)) return Undef();
        return v.kind == K_Int ? IntOp1((int64_t)nearbyint(converted), target, v) : Float((Real)converted, target);
    }
    factor = unitFactor(v.unit, target);
    if (v.kind == K_Int) return IntOp1((int64_t)nearbyint((double)v.i * factor), target, v);
    if (v.kind == K_Float) return Float((Real)((double)v.f * factor), target);
    return UndefU(target);
}
/* `value::unit` - the same number with another unit (Value.RelabelUnit). */
FIRE_FN Value relabelUnit(Value v, uint32_t target) {
    if (FIRE_UNLIKELY(!(v.kind == K_Int || v.kind == K_Float || v.kind == K_Undefined))) return kindError("Type %s carries no unit and cannot be relabelled.", v.kind);
    v.unit = target;
    return v;
}
/* The name of a kind as the VM writes it in its messages (ValueKind). */
FIRE_FN const char* coerceKindName(uint8_t kind) {
    switch (kind) {
        case K_Bool: return "Bool"; case K_Int: return "Int"; case K_Float: return "Float"; case K_Char: return "Char"; case K_String: return "String";
        case K_Class: return "Class"; case K_Lambda: return "Lambda"; case K_PtrVar: case K_PtrByte: case K_PtrElem: case K_PtrField: return "Pointer"; case K_Array: return "Array"; case K_Buffer: return "Buffer";
        case K_Word: return "Word";
        default: return "Undefined";
    }
}
/* `value!type` - int and float into each other (Value.CoerceType); `undefined` stays `undefined` (into every value type - a `defined` target is the
 * ArgumentException of its store); anything else is an ArgumentException. */
FIRE_COLD FIRE_FN Value coerceWrong(uint8_t kind, uint8_t target) {
    char text[160];
    if (target == K_String) snprintf(text, sizeof text, "Cannot coerce type %s to String: '!' does not make the text of a value (write \"\" + x or x.ToString()).", coerceKindName(kind));
    else if (target == K_Undefined) snprintf(text, sizeof text, "Cannot coerce type %s to Undefined: the operand that gives '!' its type is undefined.", coerceKindName(kind));
    else snprintf(text, sizeof text, "Cannot coerce type %s to %s.", coerceKindName(kind), coerceKindName(target));
    return fireError("ArgumentException", text);
}
/* `x!int` of a float: the nearest int (ties to even), saturated like the VM's (long)Math.Round - NaN is 0, beyond the range the largest or smallest int
 * (a C cast of such a double is undefined). */
FIRE_FN int64_t fire_realToInt(double r) {
    r = nearbyint(r);
    if (r != r) return 0;
    if (r >= 9223372036854775807.0) return (int64_t)0x7FFFFFFFFFFFFFFFLL;
    if (r <= -9223372036854775808.0) return (int64_t)(-0x7FFFFFFFFFFFFFFFLL - 1);
    return (int64_t)r;
}
FIRE_FN Value coerceType(Value v, uint8_t target) {
    if (v.kind == target) { if (target == K_Int) v.reserved = 0; return v; }   /* (`c!int`: the number of an enum value) */
    if (v.kind == K_Undefined) return v;   /* (`undefined!int` is undefined, its unit kept) */
    /* a word as an int: the same bits as a signed number (like a cast in C); as a float its unsigned value. Into a word: wordOf */
    if (v.kind == K_Word && target == K_Int) return Int((int64_t)(uint64_t)v.w);
    if (v.kind == K_Word && target == K_Float) return Float(wordReal(v));
    if (v.kind == K_Word && target == K_Char) return Char((uint16_t)v.w);
    if (v.kind == K_Int && target == K_Float) return Float((Real)v.i, v.unit);
    if (v.kind == K_Float && target == K_Int) return Int(fire_realToInt((double)v.f), v.unit);
    /* characters: the number of the 16-bit code unit; a number outside 0..65535 wraps like a 16-bit cast */
    if (v.kind == K_Int && target == K_Char) return Char((uint16_t)v.i);
    if (v.kind == K_Float && target == K_Char) return Char((uint16_t)(int64_t)nearbyint((double)v.f));
    if (v.kind == K_Char && target == K_Int) return Int(v.i);
    if (v.kind == K_Char && target == K_Float) return Float((Real)v.i);
    if (v.kind == K_Bool && target == K_Int) return Int((int64_t)(v.i != 0));   /* (`b!int`: true is 1, false 0) */
    return coerceWrong(v.kind, target);
}

/* A float rounded to a small float format, round to nearest, ties to even (exactly as Value.RoundFloatToWidth): 32 = IEEE binary32, 16 = IEEE binary16
 * (half precision, largest value 65504, a larger value becomes infinity), 8 = FP8 E4M3 (OCP "E4M3FN": bias 7, 3 mantissa bits, largest value 448, no
 * infinity - a larger value and infinity saturate to +-448, NaN stays NaN). Every step is exact in double arithmetic (scaling by powers of two). */
FIRE_FN double roundFloatToWidth(double value, int bits) {
    int mantissaBits = bits == 16 ? 10 : 3, minExponent = bits == 16 ? -14 : -6, exponent;
    double max = bits == 16 ? 65504.0 : 448.0, a, quantum, steps, whole, rest, rounded;
    if (bits == 32) return (double)(float)value;
    if (isnan(value) || value == 0) return value;
    a = fabs(value);
    if (isinf(a)) return bits == 16 ? value : copysign(max, value);
    exponent = ilogb(a);
    if (exponent < minExponent) exponent = minExponent;
    quantum = ldexp(1.0, exponent - mantissaBits);
    steps = a / quantum;
    whole = floor(steps);
    rest = steps - whole;
    if (rest > 0.5 || (rest == 0.5 && fmod(whole, 2.0) == 1.0)) whole += 1;
    rounded = whole * quantum;
    if (rounded > max) rounded = bits == 16 ? (double)INFINITY : max;
    return copysign(rounded, value);
}

/* IEEE binary16 (half precision) - the bits of a double rounded to it and the double of its bits, in the same steps as fire.Standard.BitsMethods.HalfBits/
 * HalfValue, so that the VM and a native build agree bit for bit (NaN: 0x7E00). */
FIRE_FN uint16_t halfBits(double d) {
    uint16_t sign;
    double r;
    int e;
    uint64_t raw;
    if (isnan(d)) return 0x7E00;
    memcpy(&raw, &d, sizeof raw);
    sign = (raw >> 63) ? 0x8000 : 0;
    r = roundFloatToWidth(fabs(d), 16);
    if (isinf(r)) return (uint16_t)(sign | 0x7C00);
    if (r == 0) return sign;
    e = ilogb(r);
    if (e < -14) return (uint16_t)(sign | (uint16_t)ldexp(r, 24));
    return (uint16_t)(sign | (uint16_t)((e + 15) << 10) | (uint16_t)((ldexp(r, -e) - 1.0) * 1024.0));
}
FIRE_FN double halfValue(uint16_t h) {
    int exp = h >> 10 & 31, mant = h & 1023;
    double v = exp == 0 ? ldexp((double)mant, -24) : exp == 31 ? (mant == 0 ? (double)INFINITY : (double)NAN) : ldexp(1.0 + mant / 1024.0, exp - 15);
    return (h & 0x8000) ? -v : v;
}
/* The 64 / 32 bits of a double (NaN: the standard quiet NaN, as the VM). */
FIRE_FN uint64_t fire_doubleBits(double d) { uint64_t r; if (isnan(d)) return 0x7FF8000000000000ull; memcpy(&r, &d, sizeof r); return r; }
FIRE_FN uint32_t fire_floatBits(double d) { float f; uint32_t r; if (isnan(d)) return 0x7FC00000u; f = (float)d; memcpy(&r, &f, sizeof r); return r; }
FIRE_FN double fire_bitsDouble(uint64_t b) { double d; memcpy(&d, &b, sizeof d); return d; }
FIRE_FN double fire_bitsFloat(uint32_t b) { float f; memcpy(&f, &b, sizeof f); return (double)f; }

/* `x!int[8]`, `x!byte`, `x!float[32]`, `x!float[16]` (Value.ConvertWidth): the number cut to the width - an int in two's complement, `isUnsigned` keeps
 * 0..2^bits-1, a float rounded to float32, half precision or FP8 E4M3 (roundFloatToWidth). */
/* The int `n` cut to `bits` (two's complement; `isUnsigned`: 0..2^bits-1). */
FIRE_FN Value intToWidth(Value n, int bits, bool isUnsigned) {
    uint64_t mask, raw;
    int64_t r;
    /* (an explicit width beyond the program's int - `int[64]` with `#intwidth 32`, `int[32]` with `#intwidth 16` - is kept by the value: `wide`) */
    if (bits >= 64) return IntW(n.i, n.unit, 64);
    mask = (1ull << bits) - 1;
    raw = (uint64_t)n.i & mask;
    r = (int64_t)raw;
    if (!isUnsigned && (raw & (1ull << (bits - 1)))) r -= (int64_t)(1ull << bits);
    return IntW(r, isUnsigned ? 0 : n.unit, bits == 32 && !isUnsigned ? 32 : 0);   /* (`byte`, the unsigned width, is raw data without a unit: SPEC 8.10, like the VM) */
}

FIRE_FN Value convertWidth(Value v, int bits, bool toFloat, bool isUnsigned) {
    Value n = coerceType(v, toFloat ? K_Float : K_Int);
    if (n.kind != (toFloat ? K_Float : K_Int)) return n;   /* (the error of coerceType) */
    if (toFloat) return bits < 64 ? Float((Real)roundFloatToWidth((double)n.f, bits), n.unit) : n;
    return intToWidth(n, bits, isUnsigned);
}

/* `x!word` and a store into a `word` (OpCode.ConvertWidth with the word flag, Value.ToWord): an int cut to the width (two's complement), a float rounded
 * (wordOfReal), a char its code, `undefined` stays `undefined`, a unit dropped (raw data); anything else is an ArgumentException. `implicit` (a store): an int is
 * converted, `undefined` stays, anything else (a float, a text, ...) is the ArgumentException - a float goes into a word only with `!word`. */
FIRE_FN Value wordOf(Value v, bool implicit) {
    char text[96];
    switch (v.kind) {
        case K_Word: return v;
        case K_Int: return WordV((uint64_t)(int64_t)v.i);
        default: break;
    }
    if (v.kind == K_Undefined) return v;
    if (implicit) {
        snprintf(text, sizeof text, "A word takes an int or a word, not %s (convert with '!word').", coerceKindName(v.kind));
        return fireError("ArgumentException", text);
    }
    switch (v.kind) {
        case K_Char: return WordV((uint64_t)v.i);
        case K_Float: return WordV(wordOfReal((double)v.f));
        default: break;
    }
    snprintf(text, sizeof text, "Cannot coerce type %s to Word.", coerceKindName(v.kind));
    return fireError("ArgumentException", text);
}
/* `x! + anchor` (OpCode.CoerceTypeDynamic): the value as the kind of the anchor - Value.CoerceType, which makes a word too. */
FIRE_FN Value coerceTypeTo(Value v, uint8_t target) { return target == K_Word ? wordOf(v, false) : coerceType(v, target); }

/* ---- `!` checks, `$` cuts (docs/spec/TYPING.md 4.2.1, phase 3): the checked conversions of `x!T` and of a store into a width ----
 * `x!byte`, `x!int[8]`, `x!word`, `x!char`, `x!int`, `x!float[32]` and a store of a value into a declaration of a width convert and THROW the ArgumentException
 * when the value does not fit the target (`300!byte`, `-1!word`, `70000!int[16]`, `1e40!float[32]`, `1e30!int`); `x$T` cuts (convertWidth, coerceType).
 * A float that goes to a whole number is rounded first (half to even, `2.6!int` is 3), NaN and infinity fit no whole number. The same functions run in the
 * VM and in a native build (P4). */
FIRE_COLD FIRE_FN Value widthFailed(Value v, const char* target, const char* range, const char* cut) {
    char text[240], num[48];
    int n = 0;
    if (v.kind == K_Float) n = formatReal(v.f, num);
    else if (v.kind == K_Word) n = snprintf(num, sizeof num, "%llu", (unsigned long long)(uint64_t)v.w);
    else if (v.kind == K_Char) n = snprintf(num, sizeof num, "the char %lld", (long long)v.i);
    else n = snprintf(num, sizeof num, "%lld", (long long)v.i);
    if (n < 0) n = 0;
    if (n >= (int)sizeof num) n = (int)sizeof num - 1;
    num[n] = 0;
    snprintf(text, sizeof text, "%s does not fit '%s' (%s) - '!' checks the value; '%s' cuts it.", num, target, range, cut);
    return fireError("ArgumentException", text);
}
/* the text of a width for widthFailed: "byte", "int[16]", "float[32]" - and its range */
FIRE_FN void fire_widthTexts(int bits, bool toFloat, bool isUnsigned, char* name, size_t nameCap, char* range, size_t rangeCap, char* cut, size_t cutCap) {
    if (toFloat) {
        snprintf(name, nameCap, "float[%d]", bits);
        snprintf(range, rangeCap, "%s", bits == 32 ? "up to 3.4028235E+38" : bits == 16 ? "up to 65504" : "up to 448");
        snprintf(cut, cutCap, "x$float[%d]", bits);
        return;
    }
    if (isUnsigned) { snprintf(name, nameCap, "byte"); snprintf(range, rangeCap, "0 to 255"); snprintf(cut, cutCap, "x$byte"); return; }
    snprintf(name, nameCap, "int[%d]", bits);
    if (bits >= 64) snprintf(range, rangeCap, "-9223372036854775808 to 9223372036854775807");
    else snprintf(range, rangeCap, "%lld to %lld", -(long long)(1ull << (bits - 1)), (long long)((1ull << (bits - 1)) - 1));
    snprintf(cut, cutCap, "x$int[%d]", bits);
}
FIRE_COLD FIRE_FN Value widthFailedBits(Value v, int bits, bool toFloat, bool isUnsigned) {
    char name[24], range[64], cut[24];
    fire_widthTexts(bits, toFloat, isUnsigned, name, sizeof name, range, sizeof range, cut, sizeof cut);
    return widthFailed(v, name, range, cut);
}
/* an int fits `bits` (two's complement; `isUnsigned`: 0..2^bits-1) */
FIRE_FN bool fire_intFitsWidth(int64_t i, int bits, bool isUnsigned) {
    if (isUnsigned) return i >= 0 && (bits >= 64 || (uint64_t)i < (1ull << bits));
    if (bits >= 64) return true;
    return i >= -(int64_t)(1ull << (bits - 1)) && i < (int64_t)(1ull << (bits - 1));
}
/* the whole number of a float for a checked conversion: rounded half to even; false when it is no whole number of 64 bits (NaN, infinity, out of range) */
FIRE_FN bool fire_realToIntChecked(double r, int64_t* out) {
    r = nearbyint(r);
    if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return false;
    *out = (int64_t)r;
    return true;
}
/* `x!int[8]`, `x!byte`, `x!float[32]`, a store into a declaration of a width: convertWidth, but a value that does not fit is the ArgumentException */
FIRE_FN Value convertWidthChecked(Value v, int bits, bool toFloat, bool isUnsigned) {
    if (v.kind == K_Undefined) return v;
    if (toFloat) {
        Value n = coerceType(v, K_Float);
        double f, max;
        if (n.kind != K_Float) return n;
        if (bits >= 64) return n;
        f = (double)n.f;
        /* (what rounds to the largest value fits - 65519 is 65504 in a float[16]; from half a step above it on it would be infinity, natively saturated) */
        max = bits == 32 ? 3.4028235677973366e38 : bits == 16 ? 65520.0 : 464.0;
        if (f == f && f - f == 0 && (f >= max || f <= -max)) return widthFailedBits(v, bits, true, false);
        return Float((Real)roundFloatToWidth(f, bits), n.unit);
    }
    {
        int64_t i;
        uint32_t unit = 0;
        if (v.kind == K_Int) { i = v.i; unit = v.unit; }
        else if (v.kind == K_Word) {
            if (FIRE_WORD_BITS >= 64 && (uint64_t)v.w > 0x7FFFFFFFFFFFFFFFull) return widthFailedBits(v, bits, false, isUnsigned);
            i = (int64_t)(uint64_t)v.w;
        } else if (v.kind == K_Float) {
            if (!fire_realToIntChecked((double)v.f, &i)) return widthFailedBits(v, bits, false, isUnsigned);
            unit = v.unit;
        } else if (v.kind == K_Char) i = v.i;
        else {
            Value n = coerceType(v, K_Int);   /* (a bool: 1 or 0; anything else the error of coerceType) */
            if (n.kind != K_Int) return n;
            i = n.i; unit = n.unit;
        }
        if (!fire_intFitsWidth(i, bits, isUnsigned)) return widthFailedBits(v, bits, false, isUnsigned);
        return intToWidth(IntW(i, unit, 64), bits, isUnsigned);   /* (all 64 bits: `Int` would cut to the program's int first - `int[64]` with `#intwidth 32`) */
    }
}
/* `x!word`, a store into a word (checked): an int that is negative or wider than the word, a float that is no whole number of the word after rounding, is the
 * ArgumentException; `implicit` (a store): only an int or a word - a float goes into a word only with `!word` (wordOf) */
FIRE_FN Value wordOfChecked(Value v, bool implicit) {
    char range[64];
    uint64_t max = FIRE_WORD_MASK;
    snprintf(range, sizeof range, "0 to %llu", (unsigned long long)max);
    if (v.kind == K_Word || v.kind == K_Undefined) return v;
    if (v.kind == K_Int) {
        if (v.i < 0 || (uint64_t)v.i > max) return widthFailed(v, "word", range, "x$word");
        return WordV((uint64_t)v.i);
    }
    if (v.kind == K_Float && !implicit) {
        double r = nearbyint((double)v.f);
        if (!(r >= 0 && r <= (double)max && r < 18446744073709551616.0)) return widthFailed(v, "word", range, "x$word");
        return WordV((uint64_t)r);
    }
    return wordOf(v, implicit);
}
/* the range of the program's int (`#intwidth`) */
FIRE_FN const char* fire_intRangeText(void) {
    if (FIRE_INT_CUT(0x7FFFFFFFFFFFFFFFLL) == 0x7FFFFFFFFFFFFFFFLL) return "-9223372036854775808 to 9223372036854775807";
    return FIRE_INT_CUT(0x8000LL) == 0x8000 ? "-2147483648 to 2147483647" : "-32768 to 32767";
}
/* `x!int`, `x!char` (checked; `x!float`, `x!bool` as coerceType): a float rounded, a word as its unsigned value, a char its code - a value that does not fit
 * the target (the program's int, a char 0..65535) is the ArgumentException; `$` keeps coerceType, which cuts */
FIRE_FN Value coerceTypeChecked(Value v, uint8_t target) {
    int64_t i;
    if (target != K_Int && target != K_Char) return coerceType(v, target);
    if (v.kind == K_Undefined) return v;
    if (v.kind == target) {
        if (target == K_Int) {
            v.reserved = 0;
            if (FIRE_INT_CUT(v.i) != v.i) return widthFailed(v, "int", fire_intRangeText(), "x$int");
        }
        return v;
    }
    if (v.kind == K_Float) {
        if (!fire_realToIntChecked((double)v.f, &i)) goto fail;
    } else if (v.kind == K_Word) {
        if ((uint64_t)v.w > 0x7FFFFFFFFFFFFFFFull) goto fail;
        i = (int64_t)(uint64_t)v.w;
    } else if (v.kind == K_Int || v.kind == K_Char) i = v.i;
    else return coerceType(v, target);
    if (target == K_Char) {
        if (i < 0 || i > 0xFFFF) goto fail;
        return Char((uint16_t)i);
    }
    if (FIRE_INT_CUT(i) != i) goto fail;
    return v.kind == K_Float ? Int(i, v.unit) : Int(i);
fail:
    if (target == K_Char) return widthFailed(v, "char", "0 to 65535", "x$char");
    return widthFailed(v, "int", fire_intRangeText(), "x$int");
}
FIRE_FN Value coerceTypeToChecked(Value v, uint8_t target) { return target == K_Word ? wordOfChecked(v, false) : coerceTypeChecked(v, target); }

/* ---- A number as a type argument (feature level 7, TYPING "width of a type argument"): the text is "int", "float", "byte", with a width "int[16]",
 * "float[32]", and behind ':' the unit it demands ("int[16]:m", "float:any"). One reader for the VM, the generator's tests and the runtime. ---- */
typedef struct TNum { bool isFloat, isUnsigned; int bits; /* 0: no width written */ const char* demand; /* behind ':', NULL: none */ size_t head; /* the length up to the ':' */ } TNum;
FIRE_FN bool targNumParse(const char* t, size_t len, TNum* n) {
    size_t k;
    n->isFloat = false; n->isUnsigned = false; n->bits = 0; n->demand = NULL; n->head = 0;
    if (len >= 4 && !memcmp(t, "byte", 4)) { k = 4; n->bits = 8; n->isUnsigned = true; }
    else if (len >= 5 && !memcmp(t, "float", 5)) { k = 5; n->isFloat = true; }
    else if (len >= 3 && !memcmp(t, "int", 3)) k = 3;
    else return false;
    if (k < len && t[k] == '[' && n->bits == 0) {
        size_t j = k + 1;
        int b = 0;
        if (j < len && t[j] == 'u') { n->isUnsigned = true; j++; }
        if (j >= len || t[j] < '0' || t[j] > '9') return false;   /* ("int[]": an array) */
        while (j < len && t[j] >= '0' && t[j] <= '9' && b < 1000) b = b * 10 + (t[j++] - '0');
        if (j >= len || t[j] != ']') return false;
        n->bits = b;
        k = j + 1;
    }
    if (k < len && t[k] != ':') return false;   /* (a name that only starts so, "int[8][]") */
    n->head = k;
    if (k < len) n->demand = t + k + 1;
    return true;
}
/* a float that a width holds as it is (what rounding to the width leaves alone; NaN and the infinities too) */
FIRE_FN bool fire_floatFitsWidth(double f, int bits) {
    if (bits <= 0 || bits >= 64 || !(f == f) || f - f != 0) return true;
    return (double)roundFloatToWidth(f, bits) == f;
}
/* the kind and the width of a number type argument (not its unit): an int that fits the width, a float the width holds as it is */
FIRE_FN bool targNumHolds(Value v, const TNum* n) {
    if (n->isFloat) return v.kind == K_Float && (n->bits == 0 || fire_floatFitsWidth((double)v.f, n->bits));
    return v.kind == K_Int && v.reserved == 0 && (n->bits == 0 || fire_intFitsWidth(v.i, n->bits, n->isUnsigned));
}

FIRE_FN Value negate(Value v) {
    if (v.kind == K_Int) return IntOp1((int64_t)(0 - (uint64_t)v.i), v.unit, v);
    if (v.kind == K_Word) return WordV(0 - (uint64_t)v.w);   /* (wraps: -1 as a word is the largest one) */
    if (v.kind == K_Float) return Float(-v.f, v.unit);
    if (v.kind == K_Char) return Int(0 - (int64_t)v.i);   /* (a char is its code: -'a' is -97) */
    return opFailed(v, v);
}
FIRE_FN Value lnot(Value v) {
    if (FIRE_UNLIKELY(v.kind != K_Bool)) {
        char text[80];
        if (v.kind == K_Undefined) return v;   /* (!undefined is undefined) */
        snprintf(text, sizeof text, "'!' (negation) expects bool, not %s.", coerceKindName(v.kind));
        fireError("ArgumentException", text);
        return Undef();
    }
    return Bool(v.i == 0);
}
#ifdef FIRE_UNOPT_MACROS
/* (TinyCC calls every function: a bool is turned round before the call - the rest is the function; the generated code gives a name. As one function with the
 * test in front gcc -O2 inlines otherwise, in the benchmark listint 1 % more instructions.) */
#define lnot(v) (FIRE_LIKELY((v).kind == K_Bool) ? Bool((v).i == 0) : lnot(v))
#endif

#define FIRE_BITOP(NAME, OP, SYM, WOP)                                                         \
    FIRE_FN Value NAME(Value a, Value b) {                                                     \
        if (FIRE_UNLIKELY(a.kind == K_Word || b.kind == K_Word)) return wordOp(WOP, a, b);     \
        if (FIRE_UNLIKELY(a.kind != K_Int || b.kind != K_Int) && (!charOperands(&a, &b) || a.kind != K_Int || b.kind != K_Int)) return intOpFailed(SYM, a, b); \
        if (FIRE_UNLIKELY(!unitEq(a.unit, b.unit))) { unitConflict(a.unit, b.unit); return Undef(); } \
        if (FIRE_UNLIKELY(a.reserved != 0) && a.reserved == b.reserved && enumOf(a) && enumOf(a)->flags) return EnumV(a.i OP b.i, a.reserved); \
        return IntOp(a.i OP b.i, a.unit, a, b);                                                \
    }
FIRE_BITOP(bitAnd, &, "&", W_AND)
FIRE_BITOP(bitOr, |, "|", W_OR)
FIRE_BITOP(bitXor, ^, "#", W_XOR)
#undef FIRE_BITOP
FIRE_FN Value shl(Value a, Value b) {
    if (FIRE_UNLIKELY(a.kind == K_Word || b.kind == K_Word)) return wordOp(W_SHL, a, b);
    if (FIRE_UNLIKELY(a.kind != K_Int || b.kind != K_Int) && (!charOperands(&a, &b) || a.kind != K_Int || b.kind != K_Int)) return intOpFailed("<<", a, b);
    return IntOp1((int64_t)((uint64_t)a.i << (b.i & 63)), a.unit, a);
}
FIRE_FN Value shr(Value a, Value b) {
    if (FIRE_UNLIKELY(a.kind == K_Word || b.kind == K_Word)) return wordOp(W_SHR, a, b);
    if (FIRE_UNLIKELY(a.kind != K_Int || b.kind != K_Int) && (!charOperands(&a, &b) || a.kind != K_Int || b.kind != K_Int)) return intOpFailed(">>", a, b);
    return IntOp1(a.i >> (b.i & 63), a.unit, a);
}
/* `>>>` (Value.ShiftRightLogical): the int as the unsigned number of its width (the program's int, or the wider width the value keeps), zeros in at the
 * top; a count of the width or more gives 0. A word shifts like `>>`. */
FIRE_FN int fire_intBitsOf(Value a) {
#ifdef FIRE_INT32
    if (a.wide >= 64) return 64;
    if (a.wide == 32) return 32;
#ifdef FIRE_INT16
    return 16;
#else
    return 32;
#endif
#else
    (void)a;
    return 64;
#endif
}
FIRE_FN Value ushr(Value a, Value b) {
    int w, c;
    uint64_t bits;
    if (FIRE_UNLIKELY(a.kind == K_Word || b.kind == K_Word)) return wordOp(W_SHR, a, b);
    if (FIRE_UNLIKELY(a.kind != K_Int || b.kind != K_Int) && (!charOperands(&a, &b) || a.kind != K_Int || b.kind != K_Int)) return intOpFailed(">>>", a, b);
    w = fire_intBitsOf(a);
    c = (int)(b.i & 63);
    bits = w >= 64 ? (uint64_t)a.i : (uint64_t)a.i & ((1ull << w) - 1);
    return IntOp1(c >= w ? 0 : (int64_t)(bits >> c), a.unit, a);
}
FIRE_FN Value bitNot(Value v) {
    if (FIRE_UNLIKELY(v.kind == K_Word)) return WordV(~(uint64_t)v.w);
    if (FIRE_UNLIKELY(v.kind == K_Char)) return Int(~(int64_t)v.i);   /* (its code: ~'a' is -98) */
    if (FIRE_UNLIKELY(v.kind != K_Int)) return intOpFailed("~", v, v);
    if (FIRE_UNLIKELY(v.reserved != 0) && enumOf(v) && enumOf(v)->flags) return EnumV(~v.i, v.reserved);   /* (the complement of a flag value is one too) */
    return IntOp1(~v.i, v.unit, v);
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Comparison
 * --------------------------------------------------------------------------------------------------------------------- */
/* -1, 0, 1 like Value.Compare (NaN sorts below everything, like double.CompareTo). */
FIRE_FN int compareNumeric(Value a, Value b) {
    Real x, y;
    if (a.kind == K_Int && b.kind == K_Int) return a.i < b.i ? -1 : (a.i > b.i ? 1 : 0);
    x = toR(a); y = toR(b);
    /* (NaN first: on the 8087 of Open Watcom a comparison with NaN says "less" and "equal" at once) */
    if (FIRE_UNLIKELY(isnan(x) || isnan(y))) return isnan(x) ? (isnan(y) ? 0 : -1) : 1;
    if (x < y) return -1;
    if (x > y) return 1;
    return 0;
}
/* The order of two floats of the generator's scalars, like compareNumeric (NaN below everything, like double.CompareTo in the VM): -1, 0 or 1. */
FIRE_FN int fire_cmpReal(Real x, Real y) {
    if (FIRE_UNLIKELY(isnan(x) || isnan(y))) return isnan(x) ? (isnan(y) ? 0 : -1) : 1;
    return x < y ? -1 : (x > y ? 1 : 0);
}
/* Two texts by their UTF-16 code units (string.CompareOrdinal): -1, 0 or 1. */
FIRE_FN int compareText(Value a, Value b) {
    const Str* x = strOf(a);
    const Str* y = strOf(b);
    uint32_t n = x->length < y->length ? x->length : y->length, i;
    for (i = 0; i < n; i++)
        if (x->data[i] != y->data[i]) return x->data[i] < y->data[i] ? -1 : 1;
    return x->length < y->length ? -1 : (x->length > y->length ? 1 : 0);
}
FIRE_FN int compare(Value a, Value b) {
    char msg[64];
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (isNumeric(a) && isNumeric(b)) return compareNumeric(a, b);
    } else if (isNumeric(a) && isNumeric(b)) { VPair p = alignUnits(a, b); if (FIRE_UNLIKELY(p.a.kind == K_Undefined)) return 2; return compareNumeric(p.a, p.b); }
    if (a.kind == K_Char && b.kind == K_Char) return a.i < b.i ? -1 : (a.i > b.i ? 1 : 0);
    if (a.kind == K_String && b.kind == K_String) return compareText(a, b);   /* texts by their codes (ordinal) */
    if (a.kind == K_Word || b.kind == K_Word) return wordCompare(a, b);
    if (charOperands(&a, &b)) return compare(a, b);
    if (deadOperandError(a, b)) return 2;
    snprintf(msg, sizeof msg, "Type %s is not numeric.", coerceKindName(isNumeric(a) ? b.kind : a.kind));
    fireError("ArgumentException", msg);
    return 2;   /* failed (thrown): <, <=, > and >= are all false, the generated code then looks at the unwinding flag */
}
FIRE_FN bool lt(Value a, Value b) {
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (a.kind == K_Int && b.kind == K_Int) return a.i < b.i;
        if (a.kind == K_Float && b.kind == K_Float) return compareNumeric(a, b) < 0;   /* (NaN sorts below everything, like the VM) */
    }
    return compare(a, b) < 0;
}
FIRE_FN bool le(Value a, Value b) {
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (a.kind == K_Int && b.kind == K_Int) return a.i <= b.i;
        if (a.kind == K_Float && b.kind == K_Float) return compareNumeric(a, b) <= 0;
    }
    return compare(a, b) <= 0;   /* (-1 or 0; a failed comparison gives 2) */
}
FIRE_FN bool gt(Value a, Value b) {
    int c;
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (a.kind == K_Int && b.kind == K_Int) return a.i > b.i;
        if (a.kind == K_Float && b.kind == K_Float) return compareNumeric(a, b) > 0;
    }
    c = compare(a, b);
    return c > 0 && c != 2;
}
FIRE_FN bool ge(Value a, Value b) {
    int c;
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (a.kind == K_Int && b.kind == K_Int) return a.i >= b.i;
        if (a.kind == K_Float && b.kind == K_Float) return compareNumeric(a, b) >= 0;
    }
    c = compare(a, b);
    return c >= 0 && c != 2;
}
/* Two method references (SPEC 4.2.2) are equal when they call the same method (their origin) on the same target - also when it is destroyed; a lambda
 * written as one is equal only to itself. (A method reference captures nothing - the VM keeps the code of its site as a hidden capture, which is not
 * compared: two sites that refer to one method are equal.) */
FIRE_FN bool lamSameRef(Value a, Value b) {
    const Lam* x = (const Lam*)a.p;
    const Lam* y = (const Lam*)b.p;
    if (!x || !y || !x->origin || !y->origin || (x->origin != y->origin && strcmp(x->origin, y->origin) != 0)) return false;
    if (x->on.kind != y->on.kind) return false;
    return x->on.kind == K_Class ? sameLeaf(x->on, y->on) : x->on.kind == K_Undefined || x->on.p == y->on.p;
}
/* Value.Equals: different kinds are never equal (1 != 1.0), units and widths are ignored. */
FIRE_FN bool eq(Value a, Value b) {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
        case K_Int: case K_Bool: case K_Char: return a.i == b.i;
        case K_Word: return a.w == b.w;
        case K_Float: return isnan(a.f) ? isnan(b.f) : FIRE_CC_FEQ(a.f, b.f);
        case K_Undefined: return true;
        case K_String: {
            const Str* x = strOf(a);
            const Str* y = strOf(b);
            return x == y || (x->length == y->length && memcmp(x->data, y->data, x->length * sizeof(fire_char16)) == 0);
        }
        case K_PtrVar: return a.p == b.p && a.unit == b.unit;
        case K_PtrField: return a.p == b.p && a.reserved == b.reserved;
        case K_PtrByte: case K_PtrElem: return ptrAddr(a) == ptrAddr(b);
        case K_Class: case K_Array: case K_Buffer: return sameLeaf(a, b);
        case K_Lambda: return a.p == b.p || lamSameRef(a, b);
        default: return a.p == b.p;
    }
}
FIRE_FN bool recordEq(Value a, Value b);
/* Value.OperatorEquals - the `==` of the language: numbers compare by value (`1 == 1.0`), compatible units are converted (`1m == 100cm`); two records by their
 * content (step 9). */
FIRE_FN bool opEq(Value a, Value b) {
    if (a.kind == K_Class && b.kind == K_Class && recordEq(a, b)) return true;
    if (FIRE_UNLIKELY(a.kind != b.kind) && (fire_codeOperand(a) || fire_codeOperand(b))) charOperands(&a, &b);   /* (`c == 97`: the code, like `1 == 1.0`) */
    if (FIRE_UNLIKELY(a.kind == K_Word || b.kind == K_Word) && (isNumeric(a) || a.kind == K_Word) && (isNumeric(b) || b.kind == K_Word)) {
        /* a word and a number by value: an int taken as a word (`w == -1` for the largest word), a float by its value */
        if (a.kind == K_Float || b.kind == K_Float) return FIRE_CC_FEQ((a.kind == K_Word ? wordReal(a) : toR(a)), (b.kind == K_Word ? wordReal(b) : toR(b)));
        return ((uint64_t)(a.kind == K_Word ? a.w : (uint64_t)(int64_t)a.i) & FIRE_WORD_MASK) == ((uint64_t)(b.kind == K_Word ? b.w : (uint64_t)(int64_t)b.i) & FIRE_WORD_MASK);
    }
    if (!isNumeric(a) || !isNumeric(b)) return eq(a, b);
    if (a.unit != b.unit && !unitEq(a.unit, b.unit) && unitCompatible(a.unit, b.unit)) { VPair p = alignUnits(a, b); a = p.a; b = p.b; }
    if (a.kind == K_Int && b.kind == K_Int) return a.i == b.i;
    return FIRE_CC_FEQ(toR(a), toR(b));
}
/* `==` and `!=` of two kinds that are never equal (SPEC 5.4.3; DECISIONS Nachtrag 14.12.2026 (5)): a number (int, float, word, char - its code -, an
 * enum value), a bool, a string, an array (a byte buffer too) and a lambda are five kinds; two values of two of them are never equal, and the result of
 * comparing them is not defined: `undefined`, for `==` and `!=` alike ("1" == 1, true == 1, "x" != [1]). `undefined`, an object (its class decides with
 * an operator==, otherwise by identity) and a pointer are compared as before (`x == undefined` is the test for undefined). The cases of a switch do not
 * take it: a value of another kind does not match there (opEq, OP_EqCase). The kind of a value for it: 0 - none of the five. */
FIRE_FN int fire_eqKind(Value v) {
    switch (v.kind) {
        case K_Int: case K_Float: case K_Word: case K_Char: return 1;
        case K_Bool: return FIRE_BOOL_NUMBER ? 1 : 2;
        case K_String: return 3;
        case K_Array: case K_Buffer: return 4;
        case K_Lambda: return 5;
        default: return 0;
    }
}
FIRE_FN bool fire_neverEqual(Value a, Value b) {
    int x, y;
    if (FIRE_LIKELY(a.kind == b.kind)) return false;
    x = fire_eqKind(a); y = fire_eqKind(b);
    return x != 0 && y != 0 && x != y;
}
FIRE_FN bool truthy(Value v);
/* `a == b`, `a != b` as a value: a bool, or undefined for two kinds that are never equal */
FIRE_FN Value opEqV(Value a, Value b) { return FIRE_UNLIKELY(fire_neverEqual(a, b)) ? Undef() : Bool(opEq(a, b)); }
FIRE_FN Value opNeV(Value a, Value b) { return FIRE_UNLIKELY(fire_neverEqual(a, b)) ? Undef() : Bool(!opEq(a, b)); }
/* ... as a condition (`if (a == b)`, the fused jumps): undefined is what a condition `undefined` is - not true (false, the `else`) */
FIRE_FN bool opEqC(Value a, Value b) { if (FIRE_UNLIKELY(fire_neverEqual(a, b))) return false; return opEq(a, b); }
FIRE_FN bool opNeC(Value a, Value b) { if (FIRE_UNLIKELY(fire_neverEqual(a, b))) return false; return !opEq(a, b); }
/* A condition (`if`, `while`, `for`, `do`, the left side of `&&`/`||`): true goes on; false and undefined do not (a bool that is not `defined` may be
 * undefined - DECISIONS Nachtrag 14.12.2026 (5): `if` takes true, `else` false and undefined unless an `undefined` branch takes it, a loop ends). Any
 * other value is the ArgumentException. */
FIRE_FN bool truthy(Value v) {
    if (FIRE_UNLIKELY(v.kind != K_Bool)) {
        char msg[64];
        if (v.kind == K_Undefined) return false;
        snprintf(msg, sizeof msg, "A condition must be a bool, not %s.", coerceKindName(v.kind));
        fireError("ArgumentException", msg);
        return false;
    }
    return v.i != 0;
}
/* the test of `&&` (JumpIfFalsePeek): not false - true, and undefined, which runs the right side too (`undefined && false` is false) */
FIRE_FN bool truthyOrUndef(Value v) { return v.kind == K_Undefined || truthy(v); }
/* The end of `a && b` and `a || b` once the right side ran (a was true - false for `||` - or undefined): b, but `undefined && true` and `undefined || false` are
   undefined - three-valued logic, DECISIONS Nachtrag 14.12.2026 (5) */
FIRE_FN Value fire_andRight(Value a, Value b) { return a.kind == K_Undefined && b.kind == K_Bool && b.i ? Undef() : b; }
FIRE_FN Value fire_orRight(Value a, Value b) { return a.kind == K_Undefined && b.kind == K_Bool && !b.i ? Undef() : b; }

/* ---------------------------------------------------------------------------------------------------------------------
 * Objects and ownership (SPEC 2): every object, array and byte buffer has exactly one owner - a scope or another object - and is destroyed (for an object its
 * destruct() runs, then everything it owns) when the owner is destroyed. An owner is an OwnList: for a scope a local of the generated function, for an object
 * the `owned` list in its header. Destroyed values are freed.
 *
 * Differences to the VM: a reference to a destroyed *object* is not detected (the VM keeps destroyed objects readable); a destroyed array or buffer is (see the
 * handles above).
 * --------------------------------------------------------------------------------------------------------------------- */
typedef struct Obj {
    Owned h;
    uint32_t cls;      /* class id (assigned by the generator) */
    uint16_t nfields;  /* the Value slots of the fields */
    uint16_t nraw;     /* the bytes of its packed fields behind them (objRaw; docs/spec/NATIVE_BACKEND.md "Gepackte Objekte"), 0 for most */
    /* what this object owns and the type arguments it was created with - in one block, made when it first owns something or gets type arguments (objExt;
     * most objects never do), NULL until then (docs/spec/NATIVE_BACKEND.md "Der Objektkopf") */
    struct ObjExt* ext;
#ifdef __cplusplus
    Value* fields() { return (Value*)((char*)this + FIRE_HDR(Obj)); }
#endif
} Obj;
FIRE_FN Value* objFields(Obj* o) { return (Value*)((char*)o + FIRE_HDR(Obj)); }
#ifdef FIRE_UNOPT_MACROS
#define objFields(o) ((Value*)((char*)(o) + FIRE_HDR(Obj)))
#endif
/* The packed fields of an object (`defined int n`: a C number, laid out by the generator - CppGenerator.Packed.cs): right behind its Value slots. */
FIRE_FN char* objRaw(Obj* o) { return (char*)objFields(o) + (size_t)o->nfields * sizeof(Value); }
#if defined(FIRE_HEAP_STATS) && defined(FIRE_SLOT_HDR)
/* `--stats` (ROADMAP 17), `FIRE_STATS=1` when the program starts: what lives on the heap when the main program ends (before its globals go) - the objects with
 * their Value slots by content and their packed bytes, the arrays (Value elements, packed bytes), the buffers, the lambdas, the strings - and what the C
 * library has handed out in all (glibc). On the error output. */
#if defined(__GLIBC__) && defined(__GLIBC_PREREQ)
#if __GLIBC_PREREQ(2, 33)
#include <malloc.h>
#define FIRE_HEAP_MALLINFO 1
#endif
#endif
extern FIRE_RT_DATA fire_atomic32 g_heapStrs, g_heapStrUnits;
FIRE_RT_FN const char* className(uint32_t cls);
FIRE_FN void fire_heapReport(void) {
    const char* want = getenv("FIRE_STATS");
    uint32_t i, n;
    unsigned long objs = 0, objSlots = 0, numbers = 0, undefs = 0, refs = 0, rawBytes = 0, withExt = 0;
    unsigned long arrs = 0, arrValues = 0, arrPacked = 0, arrPackedBytes = 0, bufs = 0, bufBytes = 0, lams = 0;
    if (!want || !*want || (want[0] == '0' && !want[1])) return;
#ifdef FIRE_SLOT_SEGMENTS
    n = fire_atomic_load(&g_slots.count);
#else
    n = g_slots.count;
#endif
    for (i = 0; i < n; i++) {
        Owned* h = slotHdr(i);
        if (!h) continue;
        switch (h->okind) {
            case O_Object: {
                Obj* o = (Obj*)h;
                uint32_t k;
                objs++; objSlots += o->nfields; rawBytes += o->nraw;
                if (o->ext) withExt++;
                for (k = 0; k < o->nfields; k++) {
                    int kind = objFields(o)[k].kind;
                    if (kind == K_Undefined) undefs++;
                    else if (kind == K_String || kind == K_Class || kind == K_Lambda || kind == K_Array || kind == K_Buffer) refs++;
                    else numbers++;
                }
                break;
            }
            case O_Array: {
                Arr* a = (Arr*)h;
                arrs++;
                if (a->typed && a->typed->packed)
                {
                    static const uint8_t bytesOf[] = { 0, 1, 2, 4, 8, 1, 2, 4, 8, 1, 4, 1 };   /* (E_*: the C width of a packed element) */
                    arrPacked++;
                    arrPackedBytes += (unsigned long)a->length * (a->typed->elem < sizeof bytesOf ? bytesOf[a->typed->elem] : 8u);
                }
                else arrValues += a->length;
                break;
            }
            case O_Buffer: bufs++; bufBytes += (unsigned long)((Buf*)h)->length * ((Buf*)h)->elem; break;
            default: lams++; break;
        }
    }
    fprintf(stderr, "Heap at the end (FIRE_STATS): %lu objects (%lu Value slots: %lu numbers, %lu undefined, %lu references; %lu packed bytes; %lu own something or have type arguments),\n",
        objs, objSlots, numbers, undefs, refs, rawBytes, withExt);
    fprintf(stderr, "  %lu arrays (%lu Value elements, %lu packed with about %lu bytes), %lu buffers (%lu bytes), %lu lambdas, %u strings (%u characters); a Value is %u bytes\n",
        arrs, arrValues, arrPacked, arrPackedBytes, bufs, bufBytes, lams, fire_atomic_load(&g_heapStrs), fire_atomic_load(&g_heapStrUnits), (unsigned)sizeof(Value));
    if (want[0] == 'c' || (want[0] == '2' && !want[1])) {   /* (`FIRE_STATS=classes`: the classes with the most live objects - what piles up in a long run, e.g. a field assigned `new X()` again and again, D16) */
        uint32_t top = 0, *count, k, shown;
        for (i = 0; i < n; i++) { Owned* h = slotHdr(i); if (h && h->okind == O_Object && ((Obj*)h)->cls >= top) top = ((Obj*)h)->cls + 1; }
        count = (uint32_t*)calloc(top ? top : 1, sizeof *count);
        if (count) {
            for (i = 0; i < n; i++) { Owned* h = slotHdr(i); if (h && h->okind == O_Object) count[((Obj*)h)->cls]++; }
            for (shown = 0; shown < 25; shown++) {
                uint32_t best = 0;
                for (k = 1; k < top; k++) if (count[k] > count[best]) best = k;
                if (count[best] == 0) break;
                fprintf(stderr, "  %8u live objects of %s\n", (unsigned)count[best], className(best));
                count[best] = 0;
            }
            free(count);
        }
    }
#ifdef FIRE_HEAP_MALLINFO
    { struct mallinfo2 mi = mallinfo2(); fprintf(stderr, "  the C library's heap: %lu bytes in use, %lu bytes mapped\n", (unsigned long)mi.uordblks, (unsigned long)(mi.arena + mi.hblkhd)); }
#endif
}
#else
#define fire_heapReport() ((void)0)
#endif
/* ---- Narrow fields (docs/spec/NATIVE_BACKEND.md "Schmale Felder"): a field declared `int` (with `#intwidth 32`/`16`), `float` (with `#floatwidth 32`) or
 * `bool` holds nothing but a number or a bool of that kind, or `undefined` - 8 bytes are enough (kind, a unit of 16 bits, 32 bits of payload), and two such
 * fields share the slot of one Value (the generator lays them out per class: CppGenerator.LayoutOf). Half 0 lies over the head of the slot's Value, so the
 * slot reads as a number there - every generic walk over the fields of an object (release, ownership, copy, handover) sees a value that holds no reference
 * and leaves it alone. Half 1 lies over the payload; its kind is stored XOR K_Undefined, so that the zeros of a fresh slot (Undef()) read as undefined. */
typedef struct NValue { uint8_t kind; uint8_t pad; uint16_t unit; union { int32_t i; float f; } u; } NValue;
FIRE_STATIC_ASSERT(sizeof(NValue) == 8, "A narrow field takes 8 bytes");
FIRE_FN Value nvGet(const Value* slot, int half) {
    NValue n;
    Value r;
    memcpy(&n, (const char*)slot + (half ? 8 : 0), sizeof n);
    if (half) n.kind ^= K_Undefined;
    r.kind = n.kind; r.wide = 0; r.reserved = 0; r.unit = n.unit;
    if (n.kind == K_Float) r.f = (Real)n.u.f;
    else r.i = n.kind == K_Undefined ? 0 : (int64_t)n.u.i;
    return r;
}
/* Stores `v` (of the kind of the field or undefined: the declaration checked it) - an int cut to the program's width, like a store into `int[32]`. */
FIRE_FN void nvSet(Value* slot, int half, Value v) {
    NValue n;
    if (FIRE_UNLIKELY(v.unit > 0xFFFFu)) fatal("Too many units for a narrow field.");
    n.kind = v.kind; n.pad = 0; n.unit = (uint16_t)v.unit;
    if (v.kind == K_Float) n.u.f = (float)v.f;
    else n.u.i = v.kind == K_Undefined ? 0 : (int32_t)FIRE_INT_CUT(v.i);
    if (half) n.kind ^= K_Undefined;
    memcpy((char*)slot + (half ? 8 : 0), &n, sizeof n);
}
/* A `defined` narrow field (SPEC 8.10b, NATIVE_BACKEND.md "Felder als C-Typen"): its kind and unit never change after the field's initializer stored its zero -
 * the generated code reads and writes the number alone. */
FIRE_FN int32_t nvGetI(const Value* slot, int half) { int32_t x; memcpy(&x, (const char*)slot + (half ? 8 : 0) + offsetof(NValue, u), sizeof x); return x; }
FIRE_FN void nvPutI(Value* slot, int half, int32_t x) { memcpy((char*)slot + (half ? 8 : 0) + offsetof(NValue, u), &x, sizeof x); }
FIRE_FN float nvGetF(const Value* slot, int half) { float x; memcpy(&x, (const char*)slot + (half ? 8 : 0) + offsetof(NValue, u), sizeof x); return x; }
FIRE_FN void nvPutF(Value* slot, int half, float x) { memcpy((char*)slot + (half ? 8 : 0) + offsetof(NValue, u), &x, sizeof x); }
/* Where a field lives in an object (FirePlace; for those that do not know the layout by heart - JSON, the debugger): a Value slot, the half of a narrow slot
 * (half >= 0), or a packed C number behind the slots (raw: its kind - FIRE_RAW_INT FireInt, _REAL Real, _BOOL a byte, _WORD FireWord - at byte `off`
 * of objRaw, in the static unit `unit`). */
typedef struct FirePlace { uint16_t slot; int8_t half; uint8_t raw; uint16_t off; uint32_t unit; } FirePlace;
#define FIRE_RAW_INT 1
#define FIRE_RAW_REAL 2
#define FIRE_RAW_BOOL 3
#define FIRE_RAW_WORD 4
/* The packed fields, as Values. */
FIRE_FN Value rawGetAt(const char* r, uint8_t raw, uint32_t unit) {
    switch (raw) {
        case FIRE_RAW_INT: { FireInt x; memcpy(&x, r, sizeof x); return Int(x, unit); }
        case FIRE_RAW_REAL: { Real x; memcpy(&x, r, sizeof x); return Float(x, unit); }
        case FIRE_RAW_BOOL: return Bool(*r != 0);
        default: { FireWord x; memcpy(&x, r, sizeof x); return WordV((uint64_t)x); }
    }
}
FIRE_FN Value rawGet(Obj* o, uint8_t raw, uint16_t off, uint32_t unit) { return rawGetAt(objRaw(o) + off, raw, unit); }
/* Stores a Value of the field's kind (its declaration has checked it) into a packed field. */
FIRE_FN void rawSetAt(char* r, uint8_t raw, Value v) {
    switch (raw) {
        case FIRE_RAW_INT: { FireInt x = (FireInt)v.i; memcpy(r, &x, sizeof x); break; }
        case FIRE_RAW_REAL: { Real x = v.kind == K_Float ? (Real)v.f : (Real)v.i; memcpy(r, &x, sizeof x); break; }
        case FIRE_RAW_BOOL: *r = (char)(v.i != 0); break;
        default: { FireWord x = (FireWord)v.w; memcpy(r, &x, sizeof x); break; }
    }
}
FIRE_FN void rawSet(Obj* o, uint8_t raw, uint16_t off, Value v) { rawSetAt(objRaw(o) + off, raw, v); }
/* `&obj.n` of a field declared `defined` (SPEC 8.10b): a K_PtrField - its payload is the address of the number (a packed C number, or the Value slot), `unit` the
 * number of the descriptor of the field (its name, how it is stored, its declaration; each module has its own, the runtime numbers them when they are first
 * used - under the GIL, without it under g_registryM), `reserved` the offset of pointer arithmetic (only 0 can be used). What goes through it is checked like an assignment to the field. */
typedef struct FireFieldPtr { const char* name; uint8_t raw; uint8_t declared; uint8_t unitless; uint8_t hasUnit; uint32_t unit; Value text; uint32_t id; } FireFieldPtr;   /* (unit: the one it demands - hasUnit; text: that unit for the messages) */
extern FIRE_RT_DATA FireFieldPtr** g_fieldPtrs;
extern FIRE_RT_DATA uint32_t g_fieldPtrCount, g_fieldPtrCap;
#ifdef FIRE_NO_GIL
/* (without the GIL: what the runtime numbers when it is first used - the descriptors of field pointers, the locks of the packages of a program of
 * modules - is numbered under this lock) */
extern FIRE_RT_DATA fire_mutex g_registryM;
#endif
#if defined(FIRE_NO_GIL) && defined(FIRE_MODULES)
extern FIRE_RT_DATA fire_mutex g_pluginM;   /* (one plugin registers at a time: fireRegisterPlugin) */
#endif
FIRE_FN uint32_t fieldPtrId(FireFieldPtr* d) {
    if (FIRE_UNLIKELY(d->id == 0)) {
#ifdef FIRE_NO_GIL
        /* (two threads may number the same descriptor: the second finds it numbered; the old table stays - another thread may read it) */
        fire_mutex_lock(&g_registryM);
        if (d->id != 0) { fire_mutex_unlock(&g_registryM); return d->id; }
        if (g_fieldPtrCount == g_fieldPtrCap) {
            uint32_t cap = g_fieldPtrCap ? g_fieldPtrCap * 2 : 16;
            FireFieldPtr** items = (FireFieldPtr**)fire_malloc(cap * sizeof(FireFieldPtr*));
            if (!items) outOfMemory();
            if (g_fieldPtrCount) memcpy(items, g_fieldPtrs, g_fieldPtrCount * sizeof(FireFieldPtr*));
            g_fieldPtrs = items;
            g_fieldPtrCap = cap;
        }
        g_fieldPtrs[g_fieldPtrCount] = d;
        d->id = ++g_fieldPtrCount;
        fire_mutex_unlock(&g_registryM);
#else
        if (g_fieldPtrCount == g_fieldPtrCap) {
            uint32_t cap = g_fieldPtrCap ? g_fieldPtrCap * 2 : 16;
            FireFieldPtr** items = (FireFieldPtr**)fire_realloc(g_fieldPtrs, cap * sizeof(FireFieldPtr*));
            if (!items) outOfMemory();
            g_fieldPtrs = items;
            g_fieldPtrCap = cap;
        }
        g_fieldPtrs[g_fieldPtrCount++] = d;
        d->id = g_fieldPtrCount;
#endif
    }
    return d->id;
}
FIRE_FN Value fieldPtrV(void* addr, FireFieldPtr* d) { Value r; r.kind = K_PtrField; FIRE_PAD0(r) r.reserved = 0; r.unit = fieldPtrId(d); r.p = addr; return r; }
FIRE_FN const FireFieldPtr* fieldPtrOf(Value p) { return g_fieldPtrs[p.unit - 1]; }
FIRE_FN Value placeGet(Obj* o, const FirePlace* p) {
    if (p->raw) return rawGet(o, p->raw, p->off, p->unit);
    if (p->half >= 0) return nvGet(&objFields(o)[p->slot], p->half);
    return objFields(o)[p->slot];
}

/* The part of an object that most objects never need: the list of what it owns and its type arguments. */
/* `trace`: the stack trace of an exception (its first throw, docs/spec/STACKTRACE.md; counted, shared by its copies; NULL: none) - not a field, reflection
 * and `==` do not see it. */
struct FireTrace;
FIRE_FN void fire_traceRelease(struct FireTrace* t);
typedef struct ObjExt { OwnList owned; TArgs targs; struct FireTrace* trace; } ObjExt;
FIRE_FN ObjExt* objExt(Obj* o) {
    if (FIRE_UNLIKELY(!o->ext)) {
        o->ext = (ObjExt*)fire_malloc(sizeof(ObjExt));
        if (FIRE_UNLIKELY(!o->ext)) outOfMemory();
        ownListInit(&o->ext->owned, 0, &o->h);
        o->ext->targs = NULL;
        o->ext->trace = NULL;
    }
    return o->ext;
}
FIRE_FN void fire_traceShare(Obj* to, const Obj* from);
/* The extension of an object as its memory goes (its trace is released). */
FIRE_FN void objExtFree(Obj* o) {
    if (o->ext && o->ext->trace) fire_traceRelease(o->ext->trace);
    free(o->ext);
}
/* The list of what the object owns - made now if it has none yet (8 % of the objects of the test programs own something: 40 bytes saved on the others). */
FIRE_FN OwnList* objOwned(Obj* o) { return &objExt(o)->owned; }
/* Does the object own `x` (directly)? */
FIRE_FN bool objOwns(const Obj* o, const Owned* x) { return o->ext != NULL && x->owner == &o->ext->owned; }
/* The first value the object owns (NULL: none). */
FIRE_FN Owned* objOwnedHead(const Obj* o) { return o->ext ? o->ext->owned.head : NULL; }
/* The type arguments the object was created with (NULL: none known), and setting them (no block for none). */
FIRE_FN TArgs objTArgs(const Obj* o) { return o->ext ? o->ext->targs : NULL; }
#ifdef FIRE_UNOPT_MACROS
#define objTArgs(o) ((o)->ext ? (o)->ext->targs : NULL)   /* (twice: the callers give a name) */
#endif
FIRE_FN void objSetTArgs(Obj* o, TArgs targs) { if (targs || o->ext) objExt(o)->targs = targs; }

/* A class of the program as the runtime sees it (ROADMAP 9, A0): the generated program fills a table of these (one row per class id, `g_classDescs`) instead of a
 * function with a switch over the class ids for each question. Its name, the number of fields, the field `message` (an exception that nothing catches) and the
 * whole-number field `Ticks` (a TimeSpan for the time functions) - -1 when the class has none or the program does not need it -, the destructors of the class
 * and its base classes (derived class first, NULL: none), ToString() (NULL: none) and the exception types (the ids of `catch (T e)`, HandlerInfo.types) an
 * object of the class is, ending with -1 (NULL: none). */
#ifdef FIRE_MODULES
/* Modules (ROADMAP 9, docs/spec/NATIVE_BACKEND.md "Getrennte Übersetzung"): every module serves the members of its own classes itself (its dispatchers switch over
 * them); an object of a class it does not know - of a module that needs it, of the program, of a plugin - is served through the members the class's module
 * declares by name. A table of one module for one class: its methods sorted by name (strcmp) and number of arguments (one row per number a method takes, with
 * its number of parameters), its fields sorted by name; `k` is the class as the functions of that module number it. A function of a row serves the class `k`
 * of its module (and every class derived from it that does not declare the member anew). */
typedef Value (*FireMethodFn)(uint32_t k, Value self, const Value* a, OwnList* list, uint32_t caller);
typedef struct FireMethod { const char* name; uint32_t argc; uint32_t params; FireMethodFn fn; } FireMethod;
typedef Value (*FireFieldGetFn)(uint32_t k, Value v, OwnList* list, uint32_t caller);
typedef void (*FireFieldSetFn)(uint32_t k, Value v, Value x, OwnList* list, uint32_t caller);
typedef Value (*FireFieldPtrFn)(uint32_t k, Value v);
typedef struct FireField { const char* name; int32_t index; FireFieldGetFn get; FireFieldSetFn set; FireFieldPtrFn ptr; } FireField;
typedef struct FireMembers { uint32_t k; uint32_t nmethods; const FireMethod* methods; uint32_t nfields; const FireField* fields; } FireMembers;
#endif

typedef struct FireClassDesc {
    const char* name;
    uint32_t nfields;
    int32_t messageIndex;
    int32_t ticksIndex;
    void (*destroy)(Obj* o);
    Value (*toString)(Value self);
    const int32_t* excTypes;
#ifdef FIRE_MODULES
    const char* const* isa;              /* the names of the classes of its chain, the class first (NULL-terminated) */
    const char* const* ifaces;           /* the interfaces of its chain (NULL-terminated; NULL: none) */
    const FireMembers* const* members;   /* the tables of its members, the class first, then its bases (NULL-terminated; NULL: none) */
    const TArg* (*targOf)(Obj* o, const char* cls, int k);   /* the k-th type argument of its generic base `cls` (NULL: no generic class in its chain) */
#endif
    uint32_t flags;   /* 1: `[NoCopy]` on the class or a base class - flat/copy refuse to duplicate it; 2: `Exception` or derived from it (its text, STACKTRACE.md) */
    /* a record (step 9, NULL: no record): `==` by content, the hash of a key by content, the check at the end of its construction (what it holds) */
    bool (*recEq)(Value a, Value b);
    int64_t (*recHash)(Value a);
    bool (*recCheck)(Value a);
} FireClassDesc;
extern FIRE_RT_DATA const FireClassDesc* g_classDescs;
extern FIRE_RT_DATA uint32_t g_classDescCount;
#ifdef FIRE_MODULES
/* The members of an object by name, for an object of a class the calling module does not serve (defined with the runtime's state). */
FIRE_RT_FN const FireMethod* fireFindMethod(uint32_t cls, const char* name, int argc, uint32_t* k);
FIRE_RT_FN const FireMethod* fireFindValueMethod(Value self, const char* name, int argc, uint32_t* k);
FIRE_RT_FN Value fireCallMethod(Value self, const char* name, int argc, const Value* a, OwnList* list, uint32_t caller);
FIRE_RT_FN Value fireNoMethod(Value self, const char* name, int argc);
FIRE_RT_FN bool fireCallFieldLambda(Value self, const char* name, int argc, const Value* a, OwnList* list, uint32_t caller, Value* result);
FIRE_RT_FN Value fireGetField(Value v, const char* name, OwnList* list, uint32_t caller);
FIRE_RT_FN void fireSetField(Value v, Value x, const char* name, OwnList* list, uint32_t caller);
FIRE_RT_FN Value fireFieldPtr(Value v, const char* name);
FIRE_RT_FN bool fireIsOf(uint32_t cls, const char* name);
FIRE_RT_FN bool fireClassIsSub(uint32_t cls, const char* name);
FIRE_RT_FN int fireClassScore(uint32_t cls, const char* name, int exact, int none);
FIRE_RT_FN const TArg* fireTArgOf(Obj* o, const char* cls, int k);
/* A probe on an object of any module (Reflect.Set): the member is written and read by its name (no access check for reading the old value of a field). */
FIRE_RT_FN void fireProbeRawSet(Value obj, const char* name, Value value, OwnList* list, uint32_t caller);
FIRE_RT_FN Value fireProbeRawGet(Value obj, const char* name, OwnList* list, uint32_t caller);

/* ---- fire plugins (ROADMAP 9, phase D b; docs/spec/NATIVE_BACKEND.md "Plugins"): a library module built on its own (`--linkage plugin`), loaded while the program
 * runs (`Library.Load`). Its file exports `fire_module_info`; the runtime checks it against the program (the configuration of the runtime, the interfaces of the
 * modules it needs - ROADMAP 9.6: the hashes only), gives its classes the next ids (g_classDescs grows), maps its catch types and enums to the program's by name and
 * runs its static initialisers. Only a program with linkage "shared" can load one: it fills g_pluginHost. ---- */
#define FIRE_PLUGIN_FORMAT 8   /* (8: with the feature level) */
/* The feature level of this runtime (native/tables/features.def): the generated head of a program of modules says it; a plugin or shared library of a higher one
 * is refused with what to do (docs/spec/NATIVE_BACKEND.md "Plugins"). */
#ifndef FIRE_FEATURE_LEVEL
#define FIRE_FEATURE_LEVEL 1
#endif
/* A plugin that calls a native in C of the program (`fire_cn_<function>`) the program does not export: what Load says (the function: %.*s). */
#define FIRE_PLUGIN_CNATIVE "it calls the native function '%.*s' in C, which this program does not export to plugins (natives in C are the program's: build the program again with the package of the native; of graphics and windows it exports only those its libraries call)."
typedef struct FirePlugin {
    uint32_t format;                     /* FIRE_PLUGIN_FORMAT */
    uint32_t level;                      /* the feature level of the runtime it is built for (FIRE_FEATURE_LEVEL) */
    const char* name;                    /* its module */
    const char* head;                    /* the configuration of the runtime it is built for (the hash of the head of its file) */
    uint32_t ndeps;
    const char* const* depNames;         /* the modules it needs and their interfaces it was built against ("format:hash") */
    const char* const* depAbis;
    uint32_t nclasses;
    const char* const* classNames;       /* its classes, in the order of their ids */
    uint32_t* base;                      /* fire_mb_<p>: the id of its first class (set when it is registered) */
    void (*fillClasses)(FireClassDesc* rows);   /* the descriptors of its classes (after *base is set) */
    uint32_t nenums;
    const FireEnum* enums;               /* its enums - by name the program's number (fire_enums_<p>[k + 1]) */
    uint8_t* enumMap;
    uint32_t nexc;
    const char* const* excNames;         /* its catch types - by name the program's id (fire_exct_<p>) */
    int32_t* excMap;
    const void* const* rfRows;           /* its reflection rows (const RfClass*, one per class; NULL: none) */
    void (*init)(void);                  /* the static initialisers of its classes */
    const char* (*link)(const void* (*find)(const char*));   /* Windows: fills its pointers to the program (NULL elsewhere); the name the program lacks */
    uint32_t nunits;
    const UnitInit* units;               /* its units (row 0: none), their dimensions over dimNames - by dimensions, scale and symbol the program's (unitMap) */
    uint16_t* unitMap;                   /* fire_units_<p> */
    uint32_t ndims;
    const char* const* dimNames;         /* the dimensions of its units, by name the program's (a new one in a free place of g_dimNames) */
    uint32_t nconv;
    const UnitConvFn* convTo;            /* the conversion functions of its units (UnitInit.conv/ulconv) */
    const UnitConvFn* convFrom;
    const uint8_t* convOwn;              /* 1: of a unit the plugin declares (always a new unit), 0: of a library (the program's unit when it has it) */
    uint32_t ntext;
    const TextUnit* textUnits;           /* the units a text may name (`"5in".ToFloat()`), with its numbers: those the program does not know are added */
    /* JSON (the program has `#import "json"`; NULL: it has not): the JsonClassInfo of its class k (fire_json.h; the units of the fields are the program's once
     * it is registered), the k of its class of a name (-1: none), the texts of its type arguments and back (NULL: not its own) */
    const void* (*jsonAt)(uint32_t k);
    int32_t (*jsonNamed)(const char* name);
    const char* (*jsonTargText)(const TArg* t);   /* (not jsonTArgText: a DLL defines that name as a macro) */
    const TArg* (*jsonTargFor)(const char* text);
    /* its `class extends` of classes of the program and of libraries, and of base types (`$string`, ...): the class by name and the table of the methods it adds */
    uint32_t nexts;
    const char* const* extClasses;
    const FireMembers* const* extTables;
    /* a debug build (0/NULL otherwise; docs/spec/NATIVE_DEBUG_PROTOCOL.md "sources"): its sources (file, hash) in the order of fire_dbgsrc_<p>, which the runtime fills with
     * their indexes after the program's (the debugger hears them), and its class k for the debugger (const DbgClass*: the names of its fields) */
    uint32_t nsources;
    const char* const* srcFiles;
    const char* const* srcHashes;
    int32_t* srcMap;
    const void* (*dbgClass)(uint32_t k);
    /* its arrays of a class (`string a[]`, `List<Dog>`): its entries of g_arrClasses - the program's of the same name, the others added - in arrMap
     * (fire_arrc_<p>[k + 1]) */
    uint32_t narr;
    const ArrClass* arrClasses;
    uint32_t* arrMap;
    /* the first `fire` (the program's fire_shareGlobals, firePluginShareGlobals) - or its registration after it: refShare on its static fields (NULL: it has none) */
    void (*shareGlobals)(void);
    /* lib.Unload() and the end of the program (firePluginsEnd): its own scope goes, its static fields are undefined (docs/spec/PLUGINS.md) */
    void (*unload)(void);
} FirePlugin;
/* What a program that can load plugins tells the runtime (linkage "shared"; NULL: it cannot). */
typedef struct FirePluginHost {
    const char* head;                                /* the hash of the head of its files */
    const char* (*moduleAbi)(const char* module);    /* the interface ("format:hash") of a library module of the program, NULL: none of that name */
    const char* const* excNames;                     /* its catch types by name (index = id) */
    uint32_t nexc;
    const void* (*find)(const char* name);           /* Windows: what a DLL may use of the program */
} FirePluginHost;
extern FIRE_RT_DATA const FirePluginHost* g_pluginHost;
/* The reflection rows of the plugins' classes (const RfClass*; the program's rf_find looks here after its own). */
extern FIRE_RT_DATA const void** g_pluginRf;
extern FIRE_RT_DATA uint32_t g_pluginRfCount;
/* Registers a plugin (once; again: the same answer): an array of the names of its classes, or a string that says why it does not fit. */
FIRE_RT_FN Value fireRegisterPlugin(const FirePlugin* p, OwnList* list);
/* lib.Unload() of a registered plugin (undefined; again: nothing), and the end of the program after its global scope: the plugins' own scopes (PLUGINS.md). */
FIRE_RT_FN Value firePluginUnload(const FirePlugin* p, OwnList* list);
FIRE_RT_FN void firePluginsEnd(void);
/* JSON of the classes of the plugins (the program's jsonClassAt, ... ask here for what is not in its tables): the JsonClassInfo of a class id (NULL: no class of a
 * plugin, or none with JSON), the id of a class name (-1: none), the text of a type argument of a plugin and back (NULL: none). */
FIRE_RT_FN const void* firePluginJsonAt(uint32_t cls);
FIRE_RT_FN int32_t firePluginJsonNamed(const char* name);
FIRE_RT_FN const char* firePluginTArgText(const TArg* t);
FIRE_RT_FN const TArg* firePluginTArgFor(const char* text);
/* The first `fire` of a program that loads plugins (its fire_shareGlobals): what the static fields of the plugins it registered hold is shared with the fire
 * threads from then on (FirePlugin.shareGlobals). */
FIRE_RT_FN void firePluginShareGlobals(void);
#endif
/* The catch type `Exception` (catches every exception object): always type id 0. */
#define FIRE_EXC_ANY 0

/* Runs the destructors of the object's class chain, derived class first (the descriptor of its class). */
FIRE_RT_FN void runDestructors(Obj* o);

FIRE_FN Value ObjV(Obj* o) { Value r; r.kind = K_Class; FIRE_PAD0(r) leafSet(&r, &o->h); return r; }
FIRE_FN Obj* asObj(Value v) {
    if (FIRE_UNLIKELY(v.kind != K_Class)) fatal("A member was accessed on something that is not an object.");
    return (Obj*)leafOf(v);
}
/* ---- Records (docs/ROADMAP_TASKS.md step 9): unchangeable after their construction; `==` and the hash of a key by content (the VM: RecordValues) ---- */
FIRE_FN const FireClassDesc* recordDesc(Value v) {
    if (v.kind != K_Class || !leafAlive(v)) return NULL;
    return g_classDescs[asObj(v)->cls].recEq ? &g_classDescs[asObj(v)->cls] : NULL;
}
FIRE_FN bool recordEq(Value a, Value b) {
    const FireClassDesc* d = recordDesc(a);
    if (!d || !recordDesc(b)) return false;
    if (sameLeaf(a, b)) return true;
    if (asObj(a)->cls != asObj(b)->cls) return false;
    return d->recEq(a, b);
}
/* (a field of two records: records by their content, the rest as `==`) */
FIRE_FN bool recFieldEq(Value a, Value b) { return (recordDesc(a) && recordDesc(b)) ? recordEq(a, b) : opEq(a, b); }
FIRE_FN bool recInit(const Obj* o) {
    RecInit* r;
    for (r = g_recInit; r; r = r->next) if (r->o == o) return true;
    return false;
}
FIRE_FN Value accessDenied(const char* text);
FIRE_COLD FIRE_FN void recordWriteError(const Obj* o, const char* field) {
    char text[400];
    snprintf(text, sizeof text, "The record '%s' is unchangeable: its field '%s' is written only while it is constructed - a changed copy is 'copy r with { .%s = ... }'.",
        g_classDescs[o->cls].name, field, field);
    accessDenied(text);
}
/* What a record may hold (checked at the end of its construction): numbers, texts, chars, bools, enums, undefined, records, lambdas without captures. */
FIRE_FN bool recFieldOk(Value v);
FIRE_COLD FIRE_FN bool recordFieldError(Value rec, const char* field, Value v) {
    char text[400], what[160];
    if (v.kind == K_Class) snprintf(what, sizeof what, "an object of the class '%s'", g_classDescs[asObj(v)->cls].name);
    else snprintf(what, sizeof what, "%s", v.kind == K_Array ? "an array" : v.kind == K_Buffer ? "a buffer" : "a lambda with captures");
    snprintf(text, sizeof text, "The field '%s' of the record '%s' holds %s: a record holds only what does not change - numbers, texts, enums, records, lambdas without captures.",
        field, g_classDescs[asObj(rec)->cls].name, what);
    fireError("ArgumentException", text);
    return false;
}
/* The end of `copy x with { ... }` (step 9): what a record holds; `r with { ... }` without a word: r must be a record (an object of a class needs `copy`/`flat`). */
FIRE_FN bool recordCheckV(Value v) {
    const FireClassDesc* d = recordDesc(v);
    return !d || d->recCheck(v);
}
FIRE_FN void recordRequire(Value v) {
    if (v.kind == K_Class && leafAlive(v) && !recordDesc(v))
        fireError("ArgumentException", "'with' without 'copy' or 'flat' is for records: write 'copy x with { ... }' (a deep copy) or 'flat x with { ... }'.");
}
/* The end of a constructor of class `cls`: the check of the record, when it is the class of the object (not a base constructor that runs first). */
FIRE_FN bool recordCtorEnd(Value self, uint32_t cls) {
    const FireClassDesc* d;
    if (g_unwind.active || self.kind != K_Class || !leafAlive(self) || asObj(self)->cls != cls) return true;
    d = &g_classDescs[cls];
    return !d->recCheck || d->recCheck(self);
}
/* The object of a value the generator proved to be one (an object of a known class). */
FIRE_FN Obj* objAt(Value v) { return (Obj*)leafOf(v); }
#ifdef FIRE_UNOPT_MACROS
#define objAt(v) ((Obj*)leafOf(v))
#endif

#ifdef FIRE_THREADS
extern FIRE_RT_DATA bool g_domainOn;   /* a fire thread exists: the objects of the global scope are the shared domain (flag 64) */
FIRE_FN void domainLink(OwnList* list, Owned* o);
#endif
FIRE_FN void ownLink(OwnList* list, Owned* o) {
#ifdef FIRE_THREADS
    if (FIRE_UNLIKELY(g_domainOn)) domainLink(list, o);
#endif
    o->owner = list;
    o->prev = list->tail;
    o->next = NULL;
    if (list->tail) list->tail->next = o; else list->head = o;
    list->tail = o;
}

FIRE_FN void ownUnlink(Owned* o) {
    OwnList* list = o->owner;
    if (!list) return;
    if (o->prev) o->prev->next = o->next; else list->head = o->next;
    if (o->next) o->next->prev = o->prev; else list->tail = o->prev;
    o->prev = o->next = NULL;
    o->owner = NULL;
}

FIRE_NORETURN FIRE_COLD FIRE_FN void allocFailed(void) { outOfMemory(); }

/* `new`: the object belongs to `owner` (the innermost scope of the creator, or - for `field = new X()` - the object that gets it). */
/* The bytes of a block: a header of `head` bytes and `count` elements of `elem` bytes - computed wide. A block that does not fit a size_t (16-bit DOS: 64 KB)
 * is an error, never a smaller block. (On 32 and 64 bits the compiler drops the check where it cannot happen.) */
FIRE_FN size_t blockSize(size_t head, uint32_t count, size_t elem) {
    uint64_t n = (uint64_t)head + (uint64_t)count * (uint64_t)elem;
    if (FIRE_UNLIKELY(n > (uint64_t)SIZE_MAX - 8)) return SIZE_MAX;   /* (more than this machine can address at once - 64 KB in real mode: the allocation fails) */
    return (size_t)n;
}

/* The longest value of an environment variable that Environment.Get reads (16-bit DOS: a block holds less than 64 KB). */
#if SIZE_MAX > 0xFFFFu
#define FIRE_ENV_VALUE_MAX 65536
#else
#define FIRE_ENV_VALUE_MAX 4096
#endif

/* The block of an array or a buffer (with its data): it may pass what a size_t holds where the compiler has bigger blocks (16-bit real mode, the huge model:
 * FIRE_CC_BIG_ALLOC - halloc); freed with dataFree. Elsewhere malloc and free. */
FIRE_FN void* dataAlloc(size_t head, uint32_t count, size_t elem) {
#ifdef FIRE_CC_BIG_ALLOC
    uint64_t n = (uint64_t)head + (uint64_t)count * (uint64_t)elem;
#ifndef FIRE_CC_BIG_FROM
#define FIRE_CC_BIG_FROM ((uint64_t)SIZE_MAX - 8)
#endif
    if (n > (uint64_t)FIRE_CC_BIG_FROM) {   /* (a block the C library cannot hold - or, where the dialect says so, one it holds badly) */
        void* p;
        if (FIRE_UNLIKELY(n > 0x7FFFFFF0u)) fatal("Out of memory: a block larger than 2 GB.");
        p = FIRE_CC_BIG_ALLOC((uint32_t)n);
        if (p != NULL || n > (uint64_t)SIZE_MAX - 8) return p;
    }
#endif
    return fire_malloc(blockSize(head, count, elem));
}
FIRE_FN void dataFree(void* p) {
#ifdef FIRE_CC_BIG_FREE
    if (FIRE_CC_BIG_FREE(p)) return;   /* (a big block: given back the way it was made) */
#endif
    free(p);
}
/* ... a block whose data starts as zeros (a buffer): calloc - a big block comes from the system already zero, so its pages are not touched (not part of
 * the memory the program uses) until something is written there; a StringBuilder's buffer is used up to its text only. (The dialects of big blocks: zeroed
 * by hand.) */
FIRE_FN void dataZero(void* p, uint32_t bytes);
FIRE_FN void* dataAllocZero(size_t head, uint32_t count, size_t elem) {
#if defined(FIRE_CC_BIG_ALLOC) || defined(FIRE_CC_ZERO)
    void* p = dataAlloc(head, count, elem);
    if (p) dataZero((char*)p + head, (uint32_t)((uint64_t)count * elem));
    return p;
#else
    return fire_calloc(1, blockSize(head, count, elem));
#endif
}
/* Fills / copies the data of an array or a buffer - also more than a size_t holds (the dialect of a compiler with huge blocks does it in steps: FIRE_CC_ZERO,
 * FIRE_CC_COPY; the C library's memset/memcpy of the 16-bit real mode wrap at the end of a segment). */
FIRE_FN void dataZero(void* p, uint32_t bytes) {
#ifdef FIRE_CC_ZERO
    FIRE_CC_ZERO(p, bytes);
#else
    memset(p, 0, (size_t)bytes);
#endif
}
FIRE_FN void dataCopy(void* to, const void* from, uint32_t bytes) {
#ifdef FIRE_CC_COPY
    FIRE_CC_COPY(to, from, bytes);
#else
    memcpy(to, from, (size_t)bytes);
#endif
}

/* The memory of small objects (docs/spec/NATIVE_BACKEND.md "Der Objektkopf"): without fire threads, on the hosted targets, an object of up to
 * FIRE_OBJ_POOL_MAX bytes comes from a pool - one free list per multiple of 8 bytes, refilled from blocks of the C library that grow from 16 KB to 1 MB
 * and are never given back (a freed object goes to the list of its size and is the next one of that size). malloc would add its own 8 bytes and round up
 * to 16: a Point of two packed ints (64 bytes) took 80. With fire threads (an object may be freed on another thread than the one that made it), under a
 * sanitizer (it would not see a use after free) and on the small targets the C library's malloc stays; FIRE_NO_OBJ_POOL turns the pool off. */
#if !defined(FIRE_THREADS) && !defined(FIRE_NO_OBJ_POOL) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) \
    && (defined(__linux__) || defined(__APPLE__) || defined(_WIN32) || defined(__FreeBSD__)) && SIZE_MAX > 0xFFFFu
#if defined(__clang__) && defined(__has_feature)
#if !__has_feature(address_sanitizer) && !__has_feature(thread_sanitizer) && !__has_feature(memory_sanitizer)
#define FIRE_OBJ_POOL 1
#endif
#else
#define FIRE_OBJ_POOL 1
#endif
#endif
#ifdef FIRE_OBJ_POOL
#define FIRE_OBJ_POOL_MAX 256u
typedef struct ObjPool { void* free[FIRE_OBJ_POOL_MAX / 8u + 1u]; char* bump; char* end; size_t next; } ObjPool;
extern FIRE_RT_DATA ObjPool g_objPool;
FIRE_COLD FIRE_FN void* objPoolRefill(size_t n) {
    size_t size = g_objPool.next ? g_objPool.next : (size_t)16384u;
    char* block = (char*)fire_malloc(size);
    if (FIRE_UNLIKELY(!block)) return NULL;
    if (size < (size_t)1048576u) g_objPool.next = size * 2u; else g_objPool.next = size;
    /* (the rest of the old block goes to the free lists - the bump pointer only moves on) */
    while ((size_t)(g_objPool.end - g_objPool.bump) >= 8u) {
        size_t rest = (size_t)(g_objPool.end - g_objPool.bump), c = rest > FIRE_OBJ_POOL_MAX ? FIRE_OBJ_POOL_MAX / 8u : rest / 8u;
        *(void**)g_objPool.bump = g_objPool.free[c];
        g_objPool.free[c] = g_objPool.bump;
        g_objPool.bump += c * 8u;
    }
    g_objPool.bump = block + n;
    g_objPool.end = block + size;
    return block;
}
FIRE_FN void* objMemAlloc(size_t n) {
    if (FIRE_LIKELY(n <= FIRE_OBJ_POOL_MAX)) {
        size_t c = (n + 7u) >> 3;
        void* p = g_objPool.free[c];
        if (p) { g_objPool.free[c] = *(void**)p; return p; }
        n = c << 3;
        if (FIRE_LIKELY((size_t)(g_objPool.end - g_objPool.bump) >= n)) { p = g_objPool.bump; g_objPool.bump += n; return p; }
        return objPoolRefill(n);
    }
    return fire_malloc(n);
}
FIRE_FN void objMemFree(void* p, size_t n) {
    if (FIRE_LIKELY(n <= FIRE_OBJ_POOL_MAX)) {
        size_t c = (n + 7u) >> 3;
        *(void**)p = g_objPool.free[c];
        g_objPool.free[c] = p;
        return;
    }
    free(p);
}
#else
#define objMemAlloc(n) fire_malloc(n)
#define objMemFree(p, n) free(p)
#endif
/* The bytes of an object (what objMemAlloc got for it). */
#define objMemSize(o) (FIRE_HDR(Obj) + (size_t)(o)->nraw + (size_t)(o)->nfields * sizeof(Value))

/* An object of the class `cls` with `fieldCount` Value slots and `rawBytes` bytes of packed fields (zero: their numbers start at 0). */
FIRE_FN Value newObjectR(uint32_t cls, uint32_t fieldCount, uint32_t rawBytes, OwnList* owner) {
    void* memory;
    Obj* o;
    Value* f;
    uint32_t i;
    if (FIRE_UNLIKELY(fieldCount > 0xFFFFu || rawBytes > 0xFFFFu)) fatal("A class with too many fields.");
    memory = objMemAlloc(blockSize(FIRE_HDR(Obj) + rawBytes, fieldCount, sizeof(Value)));
    if (FIRE_UNLIKELY(!memory)) allocFailed();
    o = (Obj*)memory;
    o->h.okind = O_Object;
    slotAcquire(&o->h);   /* the handle: a destroyed object is recognized by it (SPEC 2.3, 2.5) */
    o->cls = cls;
    o->h.flags = 0;
    o->ext = NULL;
    o->nfields = (uint16_t)fieldCount;
    o->nraw = (uint16_t)rawBytes;
    f = objFields(o);
    for (i = 0; i < fieldCount; i++) f[i] = Undef();
    if (rawBytes) memset(objRaw(o), 0, rawBytes);
    ownLink(owner, &o->h);
    return ObjV(o);
}
FIRE_FN Value newObject(uint32_t cls, uint32_t fieldCount, OwnList* owner) { return newObjectR(cls, fieldCount, 0, owner); }

FIRE_FN void destroyList(OwnList* list);
FIRE_FN void destroyLeaf(Owned* o);
#ifdef FIRE_REFLECTION
FIRE_FN void probeFree(Obj* o);   /* the probes of an object that is destroyed (flag 2) */
#endif
#ifdef FIRE_THREADS
FIRE_FN void originFree(Obj* o);   /* flags 4 (has `taking` copies) and 32 (is one): see the fire threads section */
#endif

#ifdef FIRE_THREADS
extern FIRE_RT_DATA fire_atomic32 g_lentCount;   /* (the lent records that live: see the lent records) */
FIRE_FN bool lentRetire(Obj* o);
#ifdef FIRE_NO_GIL
extern FIRE_RT_DATA fire_atomic32 g_lentReaderN;   /* (the fire strands that announce epochs: every one, see "Global buffers") */
FIRE_FN bool bufRetire(Owned* o);   /* (a buffer that another thread may be reading: see "Global buffers") */
#endif
#endif
/* What was destroyed during a batch is freed - and dead - when the outermost batch ends: a destructor sees every object of its scope in the state it was in when
 * it was destroyed (fields and strings intact), like in the VM (SPEC 2.3). After that its handle has expired: using it throws a DestroyedException. */
FIRE_FN void batchBegin(void) { g_zombies.depth++; }
FIRE_FN void leafFree(Owned* o);
FIRE_FN void batchEnd(void) {
    Owned* o;
    if (--g_zombies.depth > 0) return;
    o = g_zombies.head;
    g_zombies.head = NULL;
    while (g_zombies.nleaves) {
        /* the arrays and buffers of the batch (taken off the list first: what freeing them might destroy starts a list of its own) */
        Owned* few[FIRE_ZOMBIE_FEW];
        Owned** leaves = g_zombies.more;
        uint32_t n = g_zombies.nleaves, i;
        if (leaves) { g_zombies.more = NULL; g_zombies.capLeaves = 0; }
        else { memcpy(few, g_zombies.few, n * sizeof(Owned*)); leaves = few; }
        g_zombies.nleaves = 0;
        for (i = 0; i < n; i++) leafFree(leaves[i]);
        if (leaves != few) free(leaves);
    }
    while (o) {
        Owned* next = o->next;
        Obj* obj = (Obj*)o;
        Value* f = objFields(obj);
        uint32_t i;
#ifdef FIRE_THREADS
        /* (a lent record: dead from now on as well - its memory waits for the threads that may be reading it) */
        if (FIRE_UNLIKELY(fire_atomic_load(&g_lentCount) != 0) && g_classDescs[obj->cls].recEq && lentRetire(obj)) { o = next; continue; }
#endif
        for (i = 0; i < obj->nfields; i++) releaseQ(f[i]);
        slotRelease(&obj->h);   /* from now on a Value of this object is dead: using it is a DestroyedException */
#ifndef FIRE_KEEP_DESTROYED
        objExtFree(obj);
        objMemFree(obj, objMemSize(obj));
#endif
        o = next;
    }
}

/* After a constructor: one that ended with an exception made no object (SPEC 5.3) - its destructor does not run when it goes (flag 16, as for the copies of
 * `taking`); its fields and what it owns are freed as usual. */
FIRE_FN void ctorEnd(Value o) { if (FIRE_UNLIKELY(g_unwind.active) && o.kind == K_Class) asObj(o)->h.flags |= 16; }

#ifdef FIRE_VM
/* The VM in C, Debug mode: an object that a field or an array was given only a reference to dies - the VM looks at who still points to it (vm_dangle.c;
 * g_vmDangling: the objects it watches). */
extern uint32_t g_vmDangling;
void fire_vmDangling(Obj* o, OwnList* owner);
#endif
FIRE_FN void excDiscard(Value e);
#ifdef FIRE_DEBUG
FIRE_RT_FN void fire_dbgForget(const void* object);
#endif
FIRE_FN void destroy(Obj* o) {
    if (o->h.flags & 1) return;
#ifdef FIRE_DEBUG
    if (FIRE_UNLIKELY(g_dbgArmed)) fire_dbgForget(o);   /* (an exception dies with its handler now, and its memory is used again: the debugger must not take a later one for the same throw) */
#endif
#ifdef FIRE_VM
    if (FIRE_UNLIKELY(g_vmDangling != 0)) fire_vmDangling(o, o->h.owner);
#endif
    FIRE_FLAGS_OR(&o->h, 1);
#ifdef FIRE_SLOT_SEGMENTS
    /* (from now on an older Value - the sender's of a `fire handover` - says "destroyed", not "handed over": another thread may look before the slot is
     * freed at the end of the batch; the Values of the living ones stay valid for the destructors of the batch) */
    slotBornSet(o->h.slot, slotGenGet(o->h.slot));
#endif
    batchBegin();
    if ((o->h.flags & 16) || FIRE_UNLIKELY(g_zombies.quiet)) {
        /* a copy that `taking` made for a fire thread (its original still lives), or an object whose constructor threw: no destructor - nor for what reached
         * a scope while it was destroyed (see leaveSlow) */
    } else if (FIRE_UNLIKELY(g_unwind.active)) {
        /* the scope is left because of an exception: the destructor runs as ordinary code, the exception keeps unwinding afterwards */
        UnwindState saved = g_unwind;
        g_unwind.active = 0;
        runDestructors(o);
        if (FIRE_UNLIKELY(g_unwind.active) && g_unwind.kind == UW_RETHROW) excDiscard(g_unwind.value);   /* (an exception that leaves the destructor is dropped: it dies) */
        g_unwind = saved;
    } else runDestructors(o);
    if (o->ext) destroyList(&o->ext->owned);
#ifdef FIRE_REFLECTION
    if (FIRE_UNLIKELY(o->h.flags & 2)) probeFree(o);
#endif
#ifdef FIRE_THREADS
    if (FIRE_UNLIKELY(o->h.flags & 44)) originFree(o);   /* an original with copies (4), an actor (8), or a copy that knows its original (32) */
#endif
    o->h.next = g_zombies.head;   /* freed with the batch */
    g_zombies.head = &o->h;
    batchEnd();
}

/* Destroys everything on the list and empties it: the objects in creation order (their destructors run), then the arrays and buffers - like the VM (SPEC 2.3). */
FIRE_FN void destroyList(OwnList* list) {
    Owned* o = list->head;
    Owned* leaves = NULL;
    Owned* leavesTail = NULL;
    batchBegin();
    list->head = list->tail = NULL;
    while (o) {
        Owned* next = o->next;
        if (o->okind == O_Object) {
#ifdef FIRE_VM
            if (FIRE_UNLIKELY(g_vmDangling != 0) && !(o->flags & 1)) fire_vmDangling((Obj*)o, list);   /* (before it leaves its owner) */
#endif
            o->owner = NULL;
            destroy((Obj*)o);
        } else {
            o->next = NULL;
            if (leavesTail) leavesTail->next = o; else leaves = o;
            leavesTail = o;
        }
        o = next;
    }
    for (o = leaves; o;) {
        Owned* next = o->next;
        o->owner = NULL;
        destroyLeaf(o);
        o = next;
    }
    batchEnd();
}

/* An array or buffer is destroyed: the objects and inner arrays it owns are destroyed; what it holds is released and its handle expires when the batch ends - until
 * then the destructors of the batch still read it, like the objects of their scope (SPEC 2.3). */
FIRE_FN void lamDestroy(Lam* l);
FIRE_FN void destroyLeaf(Owned* o) {
    if (o->flags & 1) return;
    if (o->okind == O_Lambda) { lamDestroy(lamOfOwned(o)); return; }
    o->flags |= 1;
#ifdef FIRE_SLOT_SEGMENTS
    slotBornSet(o->slot, slotGenGet(o->slot));   /* (see destroy) */
#endif
    if (o->owner) ownUnlink(o);
    batchBegin();
    if (o->okind == O_Array) {
        Arr* a = (Arr*)o;
        if (a->parts) { OwnList* parts = a->parts; a->parts = NULL; destroyList(parts); free(parts); }
    }
    if (g_zombies.nleaves == g_zombies.capLeaves && g_zombies.nleaves >= FIRE_ZOMBIE_FEW) {
        uint32_t cap = g_zombies.capLeaves * 2;
        Owned** more = (Owned**)fire_realloc(g_zombies.more, cap * sizeof(Owned*));
        if (!more) allocFailed();
        g_zombies.more = more;
        g_zombies.capLeaves = cap;
    } else if (g_zombies.nleaves == FIRE_ZOMBIE_FEW && !g_zombies.more) {
        Owned** more = (Owned**)fire_malloc(4 * FIRE_ZOMBIE_FEW * sizeof(Owned*));
        if (!more) allocFailed();
        memcpy(more, g_zombies.few, FIRE_ZOMBIE_FEW * sizeof(Owned*));
        g_zombies.more = more;
        g_zombies.capLeaves = 4 * FIRE_ZOMBIE_FEW;
    }
    (g_zombies.more ? g_zombies.more : g_zombies.few)[g_zombies.nleaves++] = o;
    batchEnd();
}

/* (the end of the batch of a destroyed array or buffer: its memory) */
FIRE_FN void leafFree(Owned* o) {
    if (o->owner) ownUnlink(o);   /* (a destructor of the batch gave it to an owner after all: it leaves that list) */
    if (o->okind == O_Array) {
        Arr* a = (Arr*)o;
        Value* items = arrValues(a);   /* (a packed array holds numbers: nothing to release) */
        uint32_t i;
        if (items) for (i = 0; i < a->length; i++) releaseQ(items[i]);   /* (the test at the place: nearly every element is a number) */
        if (a->parts) {   /* (a list that came back in the batch: what is on it no longer points into it) */
            while (a->parts->head) ownUnlink(a->parts->head);
            free(a->parts);
        }
        if (a->typed) {
            ArrTyped* t = a->typed;
            free(t->real);
            if (t->own & AT_DATA) dataFree(t->data);
            if (t->own & AT_SELF) free(t);
        }
    }
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
    /* (a buffer of the main program or of the shared domain while fire threads run: dead now, its memory waits until no thread can be in an access) */
    if (o->okind == O_Buffer && FIRE_UNLIKELY(fire_atomic_load(&g_lentReaderN) != 0) && bufRetire(o)) return;
#endif
    slotRelease(o);
    dataFree(o);
}

/* Leaving a scope: destroys what it owns and lets go of the strings/arrays it created. What reaches the scope while it is destroyed - an object a
 * destructor gives to it (an exception that a destructor throws and catches belongs to its handler's scope and dies with it) - is destroyed as well, but without destructors: the VM's
 * scope drops it (so this ends: without destructors nothing runs that could add more). */
FIRE_FN void leaveSlow(OwnList* list) {
    if (list->head) {
        destroyList(list);
        if (FIRE_UNLIKELY(list->head != NULL)) {
            g_zombies.quiet++;
            while (list->head) destroyList(list);
            g_zombies.quiet--;
        }
    }
    if (g_pool.top > list->mark) poolRelease(list->mark);
}
/* (after nearly every statement - mostly with nothing to do: the test embedded, the work called) */
FIRE_ALWAYS_INLINE FIRE_FN void leave(OwnList* list) {
    if (FIRE_UNLIKELY(list->head != NULL) || FIRE_UNLIKELY(g_pool.top > list->mark)) leaveSlow(list);
}

/* The header of an object, an array or a buffer (null for any other value, and for an array or buffer that is already destroyed). */
#ifdef FIRE_THREADS
FIRE_FN bool lentForeign(Value v);
#endif
FIRE_FN Owned* ownedOf(Value v) {
    if ((v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer) && leafAlive(v)) {
#ifdef FIRE_THREADS
        /* (a record lent to this strand is its owner's: nothing here moves it - not even while it has no owner for a moment, on its way out of a call
         * of the owner or while the owner destroys it) */
        if (FIRE_UNLIKELY(v.kind == K_Class && fire_atomic_loadAcquire(&g_lentCount) != 0) && lentForeign(v)) return NULL;
#endif
        return leafOf(v);
    }
    if (v.kind == K_Lambda && !(((Lam*)v.p)->o.flags & 1)) return &((Lam*)v.p)->o;   /* (a lambda: its header in the counted memory) */
    return NULL;
}

/* `return`: an object (array, buffer) returned from the scope that owns it does not die with it; it goes to the caller (SPEC 2.3). */
FIRE_FN void transferOut(Value v, OwnList* list) {
    Owned* o = ownedOf(v);
    if (o && o->owner == list) ownUnlink(o);   /* (a lambda too: what it captured is in its store and travels with it) */
}

/* The caller takes over what came back from a call: an object, array or buffer without an owner, or a string/lambda that the callee retained for the trip (that
 * count now belongs to the scope's pool). */
/* A value with one more count: what a call gives its caller (the caller's `adopt` hands that count to the pool) - for a built-in method that made a string
 * in the pool. */
FIRE_FN Value retainedV(Value v) { retain(v); return v; }

FIRE_FN void adopt(Value v, OwnList* list) {
    Owned* o = ownedOf(v);
    if (o && !o->owner) ownLink(list, o);
    if (isRef(v)) {   /* (a string, a lambda) */
        Ref* r = refOf(v);
        if (r->rc != IMMORTAL) poolPush(r);   /* the count that came with the value now belongs to the pool */
    }
}

/* A string or lambda in a slot that waits while fire code runs (`f(G.name, g())`, `this.name + this.Change()`), read without a count from a place that code may
 * write (a global, a static field, a field, an element): the temporaries of `list`'s statement take a count of their own - replacing the place no longer
 * frees what the slot holds (CppGenerator Flow.Borrowed). The callee holds its own arguments (the retain of its parameters). */
FIRE_FN void holdTemp(Value v, OwnList* list) {
    (void)list;   /* (the pool of the temporaries is the thread's; `list` names the statement whose `leave` lets go of it) */
    if (isRef(v)) {
        Ref* r = refOf(v);
        if (FIRE_REF_SHARED(r)) { retainShared(r); poolPush(r); }
        else if (r->rc != IMMORTAL) { r->rc++; poolPush(r); }
    }
}

/* A value that came out of a function (a default argument), taken over by `list` like the result of a call. */
FIRE_FN Value adoptV(Value v, OwnList* list) {
    adopt(v, list);
    return v;
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Memory of the reference-counted values
 * --------------------------------------------------------------------------------------------------------------------- */
#ifdef FIRE_HEAP_STATS
/* (`--stats`: the strings that live - they have no slot - and the most values that lived at once) */
extern FIRE_RT_DATA fire_atomic32 g_heapStrs, g_heapStrUnits;
#endif
FIRE_FN void freeRef(Ref* r) {
#ifdef FIRE_HEAP_STATS
    if (R_KIND(r) == R_Str) { fire_atomic_add(&g_heapStrs, (uint32_t)-1); fire_atomic_add(&g_heapStrUnits, (uint32_t)0 - ((Str*)r)->length); }
#endif
    if (R_KIND(r) == R_Lam) {
        Lam* l = (Lam*)r;
        if (!(l->o.flags & 1)) {
            if (l->o.owner) return;   /* still owned: its owner destroys it (lamDestroy) - the memory goes then */
            lamDestroy(l);            /* (no owner: it dies with its last count - lamDestroy's own count is the last, it frees it) */
            return;
        }
        {   /* (destroyed: its store went already; the captures stay until the memory goes, like the VM's - the runtime may still call it) */
            uint32_t i;
            for (i = 0; i < l->ncaps; i++) release(lamCaps(l)[i]);
            FIRE_LAM_HOME_DROP(l->homeBox);
        }
    }
    free(r);
}

/* A lambda is destroyed (its owner ends, `delete`, a lambda that nobody owns loses its last count): what it owns goes (its store; the captures are released with the memory),
 * a call of it from the language is the DestroyedException from now on (callLamU). The memory stays while it is counted (a reference to it, a native that keeps it): the last count frees it.
 * (The count it takes here makes it the one that frees it when nobody else counts it - also against a release on another thread.) */
FIRE_FN void lamDestroy(Lam* l) {
    Value self = LamV(l);
    if (l->o.flags & 1) return;
    retain(self);
    l->o.flags |= 1;
    if (l->o.owner) ownUnlink(&l->o);
    if (l->store.head) destroyList(&l->store);
    release(self);
}

/* A fresh reference value is held by the temporary pool (count 1) until its scope ends. */
FIRE_FN void registerTemp(Ref* r, OwnList* list) {
    r->rc = 1;
    poolPush(r);
    (void)list;
}

/* A string of `length` characters: NULL when its block cannot be had (allocStr ends the program then, allocStrOr leaves it to the caller). */
FIRE_FN Str* allocStrRaw(uint32_t length, OwnList* list) {
    Str* s = (Str*)fire_malloc(blockSize(sizeof(Str), length + 1, sizeof(fire_char16)));
    fire_char16* d;
    if (FIRE_UNLIKELY(!s)) return NULL;
    s->h.type = R_Str;
    s->length = length;
    d = (fire_char16*)(s + 1);
    d[length] = 0;
    s->data = d;
    registerTemp(&s->h, list);
#ifdef FIRE_HEAP_STATS
    fire_atomic_add(&g_heapStrs, 1); fire_atomic_add(&g_heapStrUnits, length);
#endif
    return s;
}
FIRE_FN Str* allocStr(uint32_t length, OwnList* list) {
    Str* s = allocStrRaw(length, list);
    if (FIRE_UNLIKELY(!s)) allocFailed();
    return s;
}
/* A string whose length the program decides (a concatenation, Replace, PadLeft, Join - computed wide): NULL when it is longer than a string can be
 * (2147483647 characters) or its memory cannot be had; the caller returns strTooLong(length) - the OutOfMemoryException (docs/language/14-exceptions.md). */
FIRE_FN Str* allocStrOr(uint64_t length, OwnList* list) {
    if (FIRE_UNLIKELY(length > 0x7FFFFFFFu)) return NULL;
    return allocStrRaw((uint32_t)length, list);
}
FIRE_COLD FIRE_FN Value strTooLong(uint64_t length) {
    char text[120];
    if (length <= 0x7FFFFFFFu) return fire_oomThrow();
    snprintf(text, sizeof text, "A string of %llu characters is longer than one can be (at most 2147483647).", (unsigned long long)length);
    return fireError("OutOfMemoryException", text);
}
FIRE_FN fire_char16* strChars(Str* s) { return (fire_char16*)s->data; }
/* What a string becomes when it goes to another thread (FIRE_STR_CROSS, see struct Ref): a copy that no scope holds yet (count 0 - the place it goes to
 * takes the first count); a literal (immortal) stays itself. Without FIRE_STR_CROSS: the string itself. Anything else: itself. */
FIRE_FN Value strCross(Value v) {
#ifdef FIRE_STR_CROSS
    if (v.kind == K_String && refOf(v)->rc != IMMORTAL) {
        const Str* src = strOf(v);
        Str* c = (Str*)fire_malloc(blockSize(sizeof(Str), src->length + 1, sizeof(fire_char16)));
        fire_char16* d;
        if (FIRE_UNLIKELY(!c)) allocFailed();
        c->h.type = R_Str;
        c->h.rc = 0;
        c->length = src->length;
        d = (fire_char16*)(c + 1);
        memcpy(d, src->data, src->length * sizeof(fire_char16));
        d[src->length] = 0;
        c->data = d;
#ifdef FIRE_HEAP_STATS
        fire_atomic_add(&g_heapStrs, 1); fire_atomic_add(&g_heapStrUnits, c->length);
#endif
        return StrV(c);
    }
#endif
    return v;
}
/* A place that goes to another thread with its value (a field or an element of a part that `handover` moves): its string becomes a copy. */
FIRE_FN void strCrossAt(Value* p) {
#ifdef FIRE_STR_CROSS
    Value n;
    if (p->kind == K_String && (refOf(*p)->type & R_SHARED)) return;   /* (counted atomically already: a string of the globals, of a lent record) */
    n = strCross(*p);
    if (n.p != p->p) { retain(n); release(*p); *p = n; }
#else
    (void)p;
#endif
}

/* A new array; it belongs to `list` (the innermost scope of the creator, or the object that it is assigned to directly). */
FIRE_FN Arr* allocArrOr(uint32_t length, OwnList* list, bool soft) {
    Arr* a = (Arr*)dataAlloc(FIRE_HDR(Arr), length, sizeof(Value));
    Value* items;
    uint32_t i;
    if (FIRE_UNLIKELY(!a)) { if (soft) return NULL; allocFailed(); }
    a->h.okind = O_Array;
    a->h.flags = 0;
    a->length = length;
    a->parts = NULL;
    a->typed = NULL;
    items = arrItems(a);
    for (i = 0; i < length; i++) items[i] = Undef();
    slotAcquire(&a->h);
    ownLink(list, &a->h);
    return a;
}
FIRE_FN Arr* allocArr(uint32_t length, OwnList* list) { return allocArrOr(length, list, false); }

/* (a lambda without a count, an owner or a place in the pool: allocLam, and the copies for another thread) */
FIRE_FN Lam* allocLamBare(uint32_t nparams, uint32_t ncaps, Value (*fn)(Value, const Value*)) {
    Lam* l = (Lam*)fire_malloc(blockSize(FIRE_HDR(Lam), ncaps, sizeof(Value)));
    if (FIRE_UNLIKELY(!l)) allocFailed();
    l->h.type = R_Lam;
    l->o.prev = l->o.next = NULL;
    l->o.owner = NULL;
    l->o.slot = 0;
    l->o.gen = 0;
    l->o.okind = O_Lambda;
    l->o.flags = 0;
    l->store = scopeList(0);
    l->store.holder = &l->o;   /* (what the lambda owns hangs on it: the chain of owners goes through it) */
    l->nparams = nparams;
    l->ncaps = ncaps;
    l->nreq = nparams;
    l->home = 0;
    l->homeBox = NULL;
    l->h.rc = 0;
    l->on = Undef();
    l->fn = fn;
    l->dflt = NULL;
    l->targs = NULL;
    l->origin = NULL;
    l->ptypes = NULL;
    l->psigs = NULL;
#ifdef FIRE_REFLECTION
    l->sel = NULL;
    l->nsel = 0;
#endif
    return l;
}
FIRE_FN Lam* allocLam(uint32_t nparams, uint32_t ncaps, Value (*fn)(Value, const Value*), OwnList* list) {
    Lam* l = allocLamBare(nparams, ncaps, fn);
    registerTemp(&l->h, list);
    if (list) ownLink(list, &l->o);   /* (a new lambda belongs to the statement until a slot claims it, like a new array) */
    return l;
}

/* The store of a new lambda (docs/ROADMAP_TASKS.md step 8; the VM: OwnStore): what it captured and is still in the statement temporaries `temps` - the
 * copies of `taking` (and of a variable without a word), what `handover` moved - belongs to the lambda and dies with it. */
FIRE_FN void claimTree(Owned* o, OwnList* from, OwnList* to);
FIRE_FN void lamOwnStore(Lam* l, OwnList* temps) {
    uint32_t i;
    for (i = 0; i < l->ncaps; i++) {
        Owned* o = ownedOf(lamCaps(l)[i]);
        if (o && o != &l->o) claimTree(o, temps, &l->store);
    }
}
/* A copy of a lambda (`copy`, `flat`, a deep copy that reaches it, `a on obj`; the VM: ObjectCloner.CopyLambda): the same body, default values and target,
 * owned by `owner`, with a store of its own - deep: the captures that are owned are copied into it, else the same values. */
FIRE_FN Value copyValue(Value v, bool deep, OwnList* owner);
FIRE_FN Value lamCopy(Value lam, bool deep, OwnList* owner) {
    Lam* a = lamOf(lam);
    Lam* l = allocLam(a->nparams, a->ncaps, a->fn, owner);
    uint32_t i;
    l->nreq = a->nreq;
    l->dflt = a->dflt;
    l->targs = a->targs;
    l->origin = a->origin;
    l->ptypes = a->ptypes;
    l->psigs = a->psigs;
#ifdef FIRE_REFLECTION
    l->sel = a->sel;
    l->nsel = a->nsel;
#endif
    l->on = a->on;
    l->home = a->home;
    l->homeBox = a->homeBox;
    FIRE_LAM_HOME_RETAIN(l->homeBox);
    for (i = 0; i < a->ncaps; i++) {
        Value c = lamCaps(a)[i];
        if (deep && ownedOf(c)) c = copyValue(c, true, &l->store);
        lamCaps(l)[i] = c;
        retain(c);
    }
    return LamV(l);
}
/* What a call of the lambda gets for capture i (docs/ROADMAP_TASKS.md step 8; the VM: CaptureForCall). `taking` and a variable without a word (that the
 * body writes): a copy of the store's value that belongs to the call (`call`, the function scope). */
FIRE_FN Value lamCaptureCopy(Value lam, uint32_t index, OwnList* call) {
    Value c = lamCaps(lamOf(lam))[index];
    return ownedOf(c) ? copyValue(c, true, call) : c;
}
/* `handover`: the store's instance itself, lent to the call; once a call took it away (`take`), the store has none - undefined. */
FIRE_FN Value lamCaptureLent(Value lam, uint32_t index) {
    Lam* l = lamOf(lam);
    Value c = lamCaps(l)[index];
    Owned* o;
    if (c.kind != K_Class && c.kind != K_Array && c.kind != K_Buffer && c.kind != K_Lambda) return c;
    o = ownedOf(c);
    if (o && o->owner == &l->store) return c;
    lamCaps(l)[index] = Undef();
    release(c);
    return Undef();
}

/* A lambda that the runtime (or a native) keeps - a probe's handler, a job for the main program, a callback of a window: it leaves its owner and lives
 * as long as it is counted, with its store (freeRef: the last count destroys and frees it). Its creator's scope or thread does not destroy it any more. */
FIRE_FN Value lamKeep(Value v) {
    Owned* o;
    if (v.kind == K_Lambda && (o = ownedOf(v)) != NULL && o->owner) ownUnlink(o);
    return v;
}

/* The `this` of a lambda body: its `on` target. */
FIRE_FN Value lamOn(Value lam) { return lamOf(lam)->on; }
#ifdef FIRE_UNOPT_MACROS
#define lamOn(lam) (lamOf(lam)->on)
#endif
FIRE_FN Value lamCapture(Value lam, uint32_t index) { return lamCaps(lamOf(lam))[index]; }

/* `callee(args...)` with fewer arguments than parameters: the default values fill in. */
FIRE_COLD FIRE_FN Value callLamDefaults(Value callee, int argc, const Value* args, OwnList* list) {
    Lam* l = lamOf(callee);
    Value full[16];
    int i;
    uint32_t k;
    if (!l->dflt || (uint32_t)argc > l->nparams || (uint32_t)argc < l->nreq || l->nparams > 16) {
        char text[160];
        snprintf(text, sizeof text, "Wrong number of arguments: expected %u%s, got %d.", (unsigned)l->nparams, (uint32_t)argc < l->nparams ? " (the missing parameters have no default value)" : "", argc);
        return fireError("ArgumentException", text);
    }
    for (i = 0; i < argc; i++) full[i] = args[i];
    for (k = (uint32_t)argc; k < l->nparams; k++) full[k] = adoptV(l->dflt(callee, k), list);
    return l->fn(callee, full);
}
/* `a on obj` (OpCode.RebindLambda): a new lambda with the same body, captures and default values, and `on` as its `this`. */
FIRE_FN Value rebindLam(Value lam, Value on, OwnList* list) {
    Lam* a;
    Lam* l;
    if (FIRE_UNLIKELY(lam.kind != K_Lambda)) return fireError("ArgumentException", "'on' binds a lambda to an object; the value before 'on' is not a lambda.");
    a = lamOf(lam);
    if (FIRE_UNLIKELY(a->o.flags & 1)) return destroyedError(lam);
    l = lamOf(lamCopy(lam, true, list));   /* (the captures copied into the new lambda's store, as in the VM) */
    l->on = on;
    return LamV(l);
}
/* `callee(args...)` of the generated code. */
FIRE_FN Value callLamV(Value callee, int argc, const Value* args, OwnList* list) {
    Lam* l;
    if (FIRE_UNLIKELY(callee.kind != K_Lambda)) return kindError("Call of a value of type %s which is not a lambda.", callee.kind);   /* (the VM's catchable ArgumentException - OpCallSlow) */
    l = lamOf(callee);
    if (FIRE_UNLIKELY(l->nparams != (uint32_t)argc)) return callLamDefaults(callee, argc, args, list);
    return l->fn(callee, args);
}
/* `f(args)` of the generated code: a lambda whose owner ended is the DestroyedException "Access to a destroyed lambda." (docs/ROADMAP_TASKS.md step 8), a
 * lambda whose `on` target is destroyed the DestroyedException "Access to a destroyed object." (SPEC 4.2). What the runtime keeps and calls itself (a probe,
 * a callback of a native: probeRun, fire_cbLam) is not called at all when its `on` target is destroyed (lamTargetGone); the jobs of `await` and of a target
 * in another thread (callLam) are called as they are. */
#ifdef FIRE_THREADS
FIRE_FN Value lamCallAtHome(Value lam, int argc, const Value* args, OwnList* list);
#endif
FIRE_FN Value callLamUSlow(Value callee, int argc, const Value* args, OwnList* list) {
    if (FIRE_UNLIKELY(callee.kind == K_Lambda && (lamOf(callee)->o.flags & 1))) return destroyedError(callee);
#ifdef FIRE_THREADS
    /* (bound to an object that lives elsewhere: the body runs there - docs/ROADMAP_TASKS.md step 8 (e)) */
    if (FIRE_UNLIKELY(callee.kind == K_Lambda && lamOf(callee)->home != 0) && (lamOf(callee)->home == 2 || g_isThread)) return lamCallAtHome(callee, argc, args, list);
#endif
    /* (bound with `on` to an object that is destroyed: the call is the DestroyedException of the object - SPEC 4.2; the VM: OP_Call) */
    if (FIRE_UNLIKELY(callee.kind == K_Lambda && lamOf(callee)->on.kind == K_Class && !leafAlive(lamOf(callee)->on))) return destroyedError(lamOf(callee)->on);
    return callLamV(callee, argc, args, list);
}
/* (the call of the generated code, the common case at the call site: a lambda that lives, with the number of arguments it takes, bound to no object - the three tests
 * of callLamUSlow in one place, and the call itself; everything else is callLamUSlow, the same checks in the same order, the same exceptions) */
FIRE_FN Value callLamU(Value callee, int argc, const Value* args, OwnList* list) {
    if (FIRE_LIKELY(callee.kind == K_Lambda)) {
        Lam* l = lamOf(callee);
        bool plain = !(l->o.flags & 1) && l->nparams == (uint32_t)argc && l->on.kind != K_Class;
#ifdef FIRE_THREADS
        plain = plain && l->home == 0;   /* (no preprocessor line inside the macro argument below: MSVC C5101) */
#endif
        if (FIRE_LIKELY(plain)) return l->fn(callee, args);
    }
    return callLamUSlow(callee, argc, args, list);
}
/* A lambda that the runtime calls itself (a probe's handler, a callback of a native) bound with `on` to an object that is destroyed: it is skipped - not
 * called at all, its result undefined, no exception (SPEC 4.2; the VM the same, it goes through probeRun and fire_cbCall too). */
FIRE_FN bool lamTargetGone(Value lam) {
    return lam.kind == K_Lambda && lamOf(lam)->on.kind == K_Class && !leafAlive(lamOf(lam)->on);
}
/* A lambda that the runtime or a native calls (a probe, a job, a callback): in a debug build the VM runs it nested - no stops inside. */
#ifdef FIRE_NO_GIL
extern FIRE_RT_DATA int32_t g_awayDepth;
extern FIRE_RT_DATA int32_t g_mainOut;   /* (the main program's: it serves sections out of the globals - drainQueue) */
extern FIRE_RT_DATA fire_atomic32 g_sectServing;   /* (... and meanwhile a thread that asks for a section takes it itself - fire_sectionGrantedAway) */
extern FIRE_RT_DATA int64_t g_drainRest;   /* (the main program's: until when its loops serve no sections - it served FIRE_DRAIN_MS long, now it is its turn) */
extern FIRE_RT_DATA fire_atomic32 g_sectHeld, g_sectWaiters;   /* (a section of the globals is granted and has not ended: one at a time - sectClaim; the threads that wait for one) */
FIRE_FN int32_t fire_awayPause(void);
FIRE_FN void fire_awayResume(int32_t depth);
#endif
FIRE_FN Value callLam(Value callee, int argc, const Value* args, OwnList* list) {
#ifdef FIRE_DEBUG
    Value r;
    g_dbgNest++;
    r = callLamV(callee, argc, args, list);
    g_dbgNest--;
    return r;
#elif defined(FIRE_NO_GIL)
    /* (a callback of a native the main program is away in: it is back for the callback) */
    if (FIRE_UNLIKELY(g_awayDepth != 0) && !g_isThread) {
        int32_t away = fire_awayPause();
        Value r = callLamV(callee, argc, args, list);
        fire_awayResume(away);
        return r;
    }
    return callLamV(callee, argc, args, list);
#else
    return callLamV(callee, argc, args, list);
#endif
}

/* ---- `await [ f(), g() ]` (docs/ROADMAP_TASKS.md section 3): the parser made every call a lambda (res, fails, i) that keeps its result in res[i] and its
 * exception in fails[i]; the prelude's __Await.All calls this with them, then throws the first exception or gives res. */
#ifdef FIRE_TASKS
FIRE_FN bool awaitRunTasks(Value* lams, uint32_t n, Value res, Value fails, OwnList* list);
#endif
/* (a call that runs here, not in a task: its trace ends at its lambda all the same - the waiting one's frames are the section `--- awaited at ---` that
 * __Await.All gives the exception, docs/spec/STACKTRACE.md section 4) */
#ifdef FIRE_VM
void fire_vmTraceCut(int on);
#define FIRE_TRACE_CUT(call) do { fire_vmTraceCut(1); call; fire_vmTraceCut(0); } while (0)
#else
#define FIRE_TRACE_CUT(call) do { FireTFrame* const tcut_ = g_traceTop; g_traceTop = NULL; call; g_traceTop = tcut_; } while (0)
#endif
FIRE_FN Value awaitRun(Value items, Value res, Value fails, OwnList* list) {
    Arr* a;
    Value* lams;
    uint32_t i;
    if (items.kind != K_Array || !ownedOf(items)) return Undef();
    a = arrOf(items);
    lams = arrValues(a);
    if (!lams) return Undef();
#ifdef FIRE_TASKS
    if (a->length > 1 && awaitRunTasks(lams, a->length, res, fails, list)) return Undef();
#endif
    /* (one after the other: no tasks here, or the calls reach the same objects) */
    for (i = 0; i < a->length; i++) {
        Value args[3];
        if (lams[i].kind != K_Lambda) continue;
        args[0] = res; args[1] = fails; args[2] = Int((int64_t)i);
        FIRE_TRACE_CUT(callLam(lams[i], 3, args, list));
        if (g_unwind.active) return Undef();   /* (leave, terminate: the lambdas catch the exceptions of their calls) */
    }
    return Undef();
}


/* `T is of X` (OpCode.TypeParamIsOf): is the type `name` (a type argument's display text, `List<int>` too) among `names` (NULL-terminated)? */
FIRE_FN bool typeNameIn(const char* name, const char* const* names) {
    size_t n = 0;
    TNum num;
    while (*name == ' ') name++;
    while (name[n] && name[n] != '<' && name[n] != ' ') n++;
    if (targNumParse(name, n, &num) && num.bits) { name = num.isFloat ? "float" : "int"; n = strlen(name); }   /* (a number with a width is of its kind: `T is of int` in a Box<byte>) */
    for (; *names; names++) if (strncmp(*names, name, n) == 0 && (*names)[n] == 0) return true;
    return false;
}

/* CheckLambdaSignature: a value assigned to a `lambda<...>` annotation must have that many parameters (otherwise an ArgumentException) - or be undefined. */
FIRE_FN void checkLambda(Value v, int nparams) {
    if (FIRE_UNLIKELY(v.kind != K_Lambda || lamOf(v)->nparams != (uint32_t)nparams) && v.kind != K_Undefined) {   /* (undefined: no lambda yet) */
        char text[120];
        if (v.kind != K_Lambda) snprintf(text, sizeof text, "Expected a lambda with %d parameter(s), got a value that is no lambda.", nparams);
        else snprintf(text, sizeof text, "The lambda has %u parameter(s), its declaration says %d.", (unsigned)lamOf(v)->nparams, nparams);
#ifndef FIRE_LIBRARY
        fireError("ArgumentException", text);
#else
        fatal(text);
#endif
    }
}

/* CheckLambdaTypes (TYPING phase 4, R4): a lambda going into a declaration `lambda<P1, ...>` must take every value of each Pi (parameters are `in`):
 * `declared` holds per parameter (separated by `;`) the descriptors of the lambda parameter types that take Pi (separated by `,`; a parameter that is
 * not checked is empty; `a` for a declared `any`: only a lambda parameter without a type, `any` or a type parameter takes every value - DECISIONS
 * Nachtrag 21.12.2026 (4)). A parameter of the lambda that is not typed (or `any`, a type parameter) takes everything; a lambda whose types are not known
 * (made by code compiled before) passes. `isOf(ctx, a, b)`: the class `a` is `b` or derives from it (the VM; the native code passes null and lists the
 * base classes in `declared`). */
/* The full signature (DECISIONS Nachtrag 22.12.2026 (3), typing point 1: "Ja, das ist nötig."): behind the descriptors of a parameter `\x07<signature>` -
 * the full type of the declared parameter as an overload's signature writes it (`int[]`, `List<int>`, `(int lambda<int>)`; SPEC 5.4.3) -, and after the
 * parameters `\x08<descriptors>\x07<signature>`: what the lambda may give (empty: every value - `any`, `string`, which takes the text of every value,
 * `undefined`, which discards it). The lambda carries the same of its own (Lam.psigs; its result at index nparams, in ptypes the descriptor of the result -
 * in native code with the classes it derives from). A parameter of an array type or of a class with type arguments takes exactly its type (invariant;
 * `generic X` every X); the result must be one the declaration names: the same kind, a class that is the declared one or derives from it. What the
 * lambda does not say - a parameter without a type, `any`, a type parameter, a result that is not known before it is called, an array - passes as before
 * (DECISIONS 21.12.2026 (5)-(7): the call checks). `*exact`: every type is the declared one itself (the choice of an overload ranks it first). */
FIRE_FN const char* lamPartEnd(const char* d) { while (*d && *d != ';' && *d != '\x08') d++; return d; }
FIRE_FN bool lamTextHas(const char* s, size_t n, char c) { return n > 0 && memchr(s, c, n) != NULL; }
/* (the full types of two parameters or results whose kinds fit: false where the kind is one whose type is invariant and the texts differ) */
FIRE_FN bool lamSigRefine(const char* taker, size_t tn, const char* given, size_t gn, const char* kind, size_t kn, bool* exact) {
    if (tn == gn && memcmp(taker, given, tn) == 0) return true;
    *exact = false;
    if (tn == 0 || gn == 0 || lamTextHas(taker, tn, '$') || lamTextHas(given, gn, '$')) return true;
    if (kn == 7 && memcmp(kind, "k:array", 7) == 0) return false;
    if (kn > 2 && kind[0] == 'c' && (lamTextHas(taker, tn, '<') || lamTextHas(given, gn, '<')) && !(tn > 8 && memcmp(taker, "generic ", 8) == 0)) return false;
    return true;
}
/* lambdaTypesFit: the test of checkLambdaTypes without the exception (`x is of lambda<int>`); a mismatch gives the parameter (1-based; nparams + 1: the
 * result) in *bad. */
FIRE_FN bool lambdaSigFits(Value v, const char* declared, bool (*isOf)(void* ctx, const char* a, const char* b), void* ctx, uint32_t* bad, const char** badParam, bool* exactOut) {
    const Lam* l;
    const char* d = declared;
    const char* res;
    uint32_t i;
    bool exact = true;
    if (exactOut) *exactOut = false;
    if (v.kind != K_Lambda || (l = lamOf(v))->ptypes == NULL) return true;
    for (i = 0; i < l->nparams && *d && *d != '\x08'; i++) {
        const char* end = lamPartEnd(d);
        const char* sig = (const char*)memchr(d, '\x07', (size_t)(end - d));
        size_t n = sig ? (size_t)(sig - d) : (size_t)(end - d);
        const char* actual = l->ptypes[i] ? l->ptypes[i] : "";
        const char* mine = l->psigs && l->psigs[i] ? l->psigs[i] : "";
        size_t an = strlen(actual);
        bool primary = false;
        if (n > 0 && *actual && actual[0] != 'g') {
            bool ok = false;
            const char* alt = d;
            while (alt < d + n && !ok) {
                const char* sep = (const char*)memchr(alt, ',', (size_t)(d + n - alt));
                size_t k = sep ? (size_t)(sep - alt) : (size_t)(d + n - alt);
                if (k == 1 && alt[0] == 'a') ok = false;   /* (`any` declared: a typed parameter does not take every value) */
                else if (k == an && memcmp(alt, actual, an) == 0) { ok = true; primary = alt == d; }
                /* (a lambda parameter of an interface: which classes and interfaces are of it is not known here - the lambda checks its argument when it is called) */
                else if ((alt[0] == 'i' || alt[0] == 'c') && actual[0] == 'i') ok = true;
                /* (the declared class `c:X`: a lambda parameter of a class X derives from; the native code lists those classes in `declared` and has no isOf) */
                else if (alt[0] == 'c' && actual[0] == 'c' && isOf) {
                    char name[160];
                    if (k - 2 < sizeof name) { memcpy(name, alt + 2, k - 2); name[k - 2] = 0; ok = isOf(ctx, name, actual + 2); }
                }
                alt = sep ? sep + 1 : d + n;
            }
            if (!ok) { if (bad) *bad = i + 1; if (badParam) *badParam = d; return false; }
        }
        if (sig == NULL || !*mine) exact = false;
        else if (primary) {
            if (!lamSigRefine(mine, strlen(mine), sig + 1, (size_t)(end - sig - 1), actual, an, &exact)) { if (bad) *bad = i + 1; if (badParam) *badParam = d; return false; }
        } else if (strlen(mine) != (size_t)(end - sig - 1) || memcmp(mine, sig + 1, strlen(mine)) != 0) exact = false;
        d = *end == ';' ? end + 1 : end;
    }
    if (i < l->nparams) exact = false;
    res = strchr(declared, '\x08');
    if (res == NULL || l->psigs == NULL) exact = false;
    else {
        const char* sig = strchr(res + 1, '\x07');
        const char* actual = l->ptypes[l->nparams] ? l->ptypes[l->nparams] : "";
        const char* mine = l->psigs[l->nparams] ? l->psigs[l->nparams] : "";
        size_t n = sig ? (size_t)(sig - res - 1) : strlen(res + 1);
        bool primary = false;
        if (n > 0 && *actual && actual[0] != 'g') {
            bool ok = false;
            const char* a = actual;
            while (*a && !ok) {   /* (each thing the lambda's result is: its kind; in native code a class with the classes it derives from) */
                const char* asep = strchr(a, ',');
                size_t ak = asep ? (size_t)(asep - a) : strlen(a);
                const char* alt = res + 1;
                while (alt < res + 1 + n && !ok) {
                    const char* sep = (const char*)memchr(alt, ',', (size_t)(res + 1 + n - alt));
                    size_t k = sep ? (size_t)(sep - alt) : (size_t)(res + 1 + n - alt);
                    if (k == ak && memcmp(alt, a, ak) == 0) { ok = true; primary = a == actual && alt == res + 1; }
                    else if (a[0] == 'i' && (alt[0] == 'i' || alt[0] == 'c')) ok = true;   /* (an interface: what it is at run time the call says) */
                    else if (a[0] == 'c' && (alt[0] == 'c' || alt[0] == 'i')) {
                        if (!isOf) ok = alt[0] == 'i';   /* (native code: the classes are listed; which interfaces a class implements is not) */
                        else {
                            char want[160], have[160];
                            if (k - 2 < sizeof want && ak - 2 < sizeof have) {
                                memcpy(want, alt + 2, k - 2); want[k - 2] = 0;
                                memcpy(have, a + 2, ak - 2); have[ak - 2] = 0;
                                ok = isOf(ctx, have, want);
                            }
                        }
                    }
                    alt = sep ? sep + 1 : res + 1 + n;
                }
                a = asep ? asep + 1 : a + ak;
            }
            if (!ok) { if (bad) *bad = l->nparams + 1; if (badParam) *badParam = res + 1; return false; }
        }
        if (sig == NULL || !*mine) exact = false;
        else if (primary) {
            const char* first = strchr(actual, ',');
            if (!lamSigRefine(sig + 1, strlen(sig + 1), mine, strlen(mine), actual, first ? (size_t)(first - actual) : strlen(actual), &exact)) {
                if (bad) *bad = l->nparams + 1;
                if (badParam) *badParam = res + 1;
                return false;
            }
        } else if (strcmp(mine, sig + 1) != 0) exact = false;
    }
    if (exactOut) *exactOut = exact;
    return true;
}
FIRE_FN bool lambdaTypesFit(Value v, const char* declared, bool (*isOf)(void* ctx, const char* a, const char* b), void* ctx, uint32_t* bad, const char** badParam) {
    return lambdaSigFits(v, declared, isOf, ctx, bad, badParam, NULL);
}
/* (the text of a parameter or a result for the message: its full type where the text carries one, else its first descriptor) */
FIRE_FN void lamPartText(const char* d, char* out, size_t cap) {
    const char* end = lamPartEnd(d);
    const char* sig = (const char*)memchr(d, '\x07', (size_t)(end - d));
    const char* from;
    size_t k;
    /* (the full type where it says more than the kind: an array, a class with type arguments, a lambda type) */
    if (sig && (memchr(sig, '$', (size_t)(end - sig)) || !(memchr(sig, '[', (size_t)(end - sig)) || memchr(sig, '<', (size_t)(end - sig)) || memchr(sig, '(', (size_t)(end - sig))))) { end = sig; sig = NULL; }
    from = sig ? sig + 1 : d;
    k = sig ? (size_t)(end - from) : (size_t)((const char*)(memchr(d, ',', (size_t)(end - d)) ? memchr(d, ',', (size_t)(end - d)) : end) - d);
    if (!sig && k > 2 && from[1] == ':') { from += 2; k -= 2; }
    if (k >= cap) k = cap - 1;
    memcpy(out, from, k); out[k] = 0;
}
FIRE_FN void checkLambdaTypes(Value v, const char* declared, bool (*isOf)(void* ctx, const char* a, const char* b), void* ctx) {
    uint32_t i = 0;
    const char* d = declared;
    if (!lambdaTypesFit(v, declared, isOf, ctx, &i, &d)) {
        const Lam* l = lamOf(v);
        const char* own = l->psigs && l->psigs[i - 1] ? l->psigs[i - 1] : "";
        const char* actual = (strchr(own, '[') || strchr(own, '<') || strchr(own, '(')) && !strchr(own, '$') ? own : l->ptypes[i - 1];
        char text[400], want[120], have[120];
        size_t hn;
        lamPartText(d, want, sizeof want);
        if (actual == l->ptypes[i - 1] && actual[0] && actual[1] == ':') actual += 2;
        hn = strcspn(actual, ",");
        if (hn >= sizeof have) hn = sizeof have - 1;
        memcpy(have, actual, hn); have[hn] = 0;
        if (i == l->nparams + 1) snprintf(text, sizeof text, "The lambda gives '%s', its declaration '%s' - a lambda gives at most what its declaration says.", have, want);
        else if (!strcmp(want, "a") || (d[0] == 'a' && (d[1] == 0 || d[1] == ';' || d[1] == '\x07' || d[1] == '\x08')))
            snprintf(text, sizeof text, "The lambda takes '%s' as parameter %u, its declaration passes 'any' - a lambda must take every value its declaration passes: give the parameter the type 'any' and narrow it inside, or declare the type it takes.",
            have, (unsigned)i);
        else snprintf(text, sizeof text, "The lambda takes '%s' as parameter %u, its declaration passes '%s' - a lambda must take every value its declaration passes.",
            have, (unsigned)i, want);
#ifndef FIRE_LIBRARY
        fireError("ArgumentException", text);
#else
        fatal(text);
#endif
    }
}

/* A lambda type as a type argument or as the element of an array, "lambda/<n>/<text>": the text of CheckLambdaTypes it carries, written in letters,
 * digits and `_XX` (the compiler's fcLambdaTArgText). NULL: "lambda/<n>" alone - a lambda of n parameters. */
FIRE_FN const char* lamTArgDecode(const char* name, char* out, size_t cap) {
    const char* s = strncmp(name, "lambda/", 7) == 0 ? strchr(name + 7, '/') : NULL;
    size_t n = 0;
    if (!s) return NULL;
    for (s++; *s && n + 1 < cap; s++) {
        if (*s == '_' && s[1] && s[2]) {
            int hi = s[1] <= '9' ? s[1] - '0' : s[1] - 'A' + 10, lo = s[2] <= '9' ? s[2] - '0' : s[2] - 'A' + 10;
            out[n++] = (char)(hi * 16 + lo);
            s += 2;
        } else out[n++] = *s;
    }
    out[n] = 0;
    return *s ? NULL : out;   /* (too long for the buffer: by the number of parameters) */
}
/* (the type as a program writes it, for a message: "(int lambda<int,string>)" - `types`: the decoded text) */
FIRE_FN void lamTypesDisplay(const char* types, int nparams, char* out, size_t cap) {
    const char* res = strchr(types, '\x08');
    const char* rsig = res ? strchr(res, '\x07') : NULL;
    const char* d = types;
    size_t n;
    int i;
    snprintf(out, cap, "(%s lambda<", rsig ? rsig + 1 : "any");
    for (i = 0; i < nparams; i++) {
        const char* end = lamPartEnd(d);
        const char* sig = (const char*)memchr(d, '\x07', (size_t)(end - d));
        n = strlen(out);
        if (n + 4 >= cap) break;
        if (i) out[n++] = ',';
        if (sig && (size_t)(end - sig - 1) < cap - n - 3) { memcpy(out + n, sig + 1, (size_t)(end - sig - 1)); n += (size_t)(end - sig - 1); out[n] = 0; }
        else snprintf(out + n, cap - n, "any");
        d = *end == ';' ? end + 1 : end;
    }
    n = strlen(out);
    snprintf(out + n, cap - n, ">)");
}

/* A parameter of a lambda declaration whose type is a type parameter (`lambda<T>`, TYPING phase 4, DECISIONS Nachtrag 21.12.2026 (5)): `declared` names it
 * `t:<token>`, the running code resolves the token to the type argument (`display`, NULL: not known - not checked; for a class `isA`, the names it is:
 * NULL when the caller's isOf asks its classes) and these are its descriptors as the compiler writes them for that type. */
FIRE_FN size_t lamTArgDesc(const char* display, const char* const* isA, char* out, size_t cap) {
    char head[160];
    size_t n = 0, k = 0;
    TNum num;
    if (cap == 0) return 0;
    out[0] = 0;
    if (display == NULL || !display[0]) return 0;
    while (display[k] && display[k] != ' ' && display[k] != ':' && display[k] != '<' && k + 1 < sizeof head) { head[k] = display[k]; k++; }
    head[k] = 0;
#define FIRE_LTD_(...) do { int w_ = snprintf(out + n, cap - n, __VA_ARGS__); if (w_ > 0) n += (size_t)w_; if (n >= cap) { n = cap - 1; } } while (0)
    if (strstr(display, "[]")) FIRE_LTD_("k:array,k:class");
    else if (!strcmp(head, "any")) FIRE_LTD_("a");
    else if (strstr(display, "lambda")) FIRE_LTD_("k:lambda");
    else if (targNumParse(head, k, &num)) { if (num.isFloat) FIRE_LTD_("k:float"); else FIRE_LTD_("k:int,k:float,k:word"); }   /* (with a width too: "int[16]", "byte") */
    else if (!strcmp(head, "bool")) FIRE_LTD_("k:bool");
    else if (!strcmp(head, "char")) FIRE_LTD_("k:char,k:int");
    else if (!strcmp(head, "word")) FIRE_LTD_("k:word,k:float");
    else if (!strcmp(head, "string")) FIRE_LTD_("k:string");
    else if (!strcmp(head, "class")) FIRE_LTD_("k:class");
    else {
        FIRE_LTD_("c:%s,i:%s,e:%s,k:class", head, head, head);
        if (isA) for (; *isA; isA++) FIRE_LTD_(",c:%s", *isA);
    }
#undef FIRE_LTD_
    return n;
}
/* checkLambdaTypes (and its test) of a declaration with `t:<token>` parameters: each resolved by `res` (the VM: the token's text; the native code: the index
 * of a type argument it passes) */
typedef const char* (*LamTRes)(void* rctx, const char* token, size_t n, const char* const** isA);
FIRE_FN const char* lamSubstT(const char* declared, LamTRes res, void* rctx, char* out, size_t cap) {
    const char* s = declared;
    size_t n = 0;
    bool start = true;
    if (cap == 0) return declared;
    bool sig = false;   /* (inside the full type of a parameter: no descriptors) */
    while (*s && n + 1 < cap) {
        if (*s == '\x07') sig = true; else if (*s == ';' || *s == '\x08') sig = false;
        if (start && !sig && s[0] == 't' && s[1] == ':') {
            const char* e = s + 2;
            const char* const* isA = NULL;
            const char* display;
            while (*e && *e != ',' && *e != ';' && *e != '\x07' && *e != '\x08') e++;
            display = res(rctx, s + 2, (size_t)(e - s - 2), &isA);
            n += lamTArgDesc(display, isA, out + n, cap - n);
            s = e;
            start = false;
            continue;
        }
        start = *s == ',' || *s == ';';
        out[n++] = *s++;
    }
    out[n] = 0;
    return out;
}
FIRE_FN void checkLambdaTypesT(Value v, const char* declared, LamTRes res, void* rctx, bool (*isOf)(void* ctx, const char* a, const char* b), void* ctx) {
    char buf[512];   /* (small: the stack of a 16-bit target) */
    if (v.kind != K_Lambda || lamOf(v)->ptypes == NULL) return;
    checkLambdaTypes(v, lamSubstT(declared, res, rctx, buf, sizeof buf), isOf, ctx);
}
/* The resolver of the native code: `rctx` the type arguments it passes (const TArg*[]), the token `c<i>` (of the object: none is `any`, its raw form) or `m<i>`
 * (of the call: none is not known) */
FIRE_FN const char* fireLamTRes(void* rctx, const char* token, size_t n, const char* const** isA) {
    const TArg* ta = ((const TArg* const*)rctx)[atoi(token + 1)];
    (void)n;
    if (!ta) return token[0] == 'c' ? "any" : NULL;
    *isA = ta->isA;
    return ta->display;
}
/* `x is of lambda<int, T>` (TYPING phase 4): a lambda with that many parameters whose parameters take the declared types - as CheckLambdaSignature and
 * CheckLambdaTypes check them, without the exception */
FIRE_FN bool lambdaIsOf(Value v, int nparams, const char* declared, LamTRes res, void* rctx, bool (*isOf)(void* ctx, const char* a, const char* b), void* ctx) {
    char buf[512];   /* (small: the stack of a 16-bit target) */
    if (v.kind != K_Lambda || lamOf(v)->nparams != (uint32_t)nparams) return false;
    if (!declared || !declared[0]) return true;
    return lambdaTypesFit(v, res ? lamSubstT(declared, res, rctx, buf, sizeof buf) : declared, isOf, ctx, NULL, NULL);
}

/* A value does not have the unit that its declaration demands (an UnitMismatchException; defined with the exceptions). */
FIRE_FN void unitMismatch(Value v, Value expectedText);

/* `obj.field = x` by the index of the field (the object is alive; the generated code checked the declaration of the field): like the sf_ helpers. */
FIRE_FN void setFieldAt(Value v, uint32_t index, Value x) {
    Obj* o = objAt(v);
    Value old = objFields(o)[index];
    objFields(o)[index] = x;
    FIRE_DOM_STORE(&o->h, x);
    retain(x);
    release(old);
}

/* A parameter or field declared int/float/bool (DeclaredKind): a value of that kind or undefined; a whole number for a float becomes one, a value of an enum
 * its number (`int n = Color.Blue` is 2), anything else is an
 * ArgumentException (the generated code then looks at the unwinding flag). `unitless`: declared without a unit - a number with one is converted like
 * adaptUnit(v, unitless) first (another dimension is a UnitMismatchException). */
FIRE_FN Value adaptUnit(Value v, uint32_t unit, bool dimensionOnly, bool toFloat, Value expectedText);
FIRE_COLD FIRE_FN Value guardKindSlow(Value v, uint8_t kind, bool unitless, const char* what, Value unitlessText) {
    char text[200];
    if (v.kind == K_Undefined) return v;
    if (unitless && (v.kind == K_Int || v.kind == K_Float) && v.unit != 0) {
        v = adaptUnit(v, 0, false, false, unitlessText);
        if (!unitEq(v.unit, 0)) return Undef();   /* (thrown) */
        v.unit = 0;
    }
    if (v.kind == K_Int) v.reserved = 0;   /* (an `int` takes the number of a value of an enum: DeclaredKind.Accept of the VM) */
    if (v.kind == kind) return v;
    if (kind == K_Int && v.kind == K_Char) return Int((int64_t)v.i, 0);   /* (a char widens into an int as its code - TYPING 4.2, as the compiler does it) */
    if (kind == K_Float && v.kind == K_Int) return Float((Real)v.i, v.unit);
    if (kind == K_Float && v.kind == K_Word) return Float(wordReal(v));   /* (a word as its unsigned value) */
    snprintf(text, sizeof text, "%s is %s, not %s.", what, kind == K_Int ? "an int" : kind == K_Float ? "a float" : kind == K_Char ? "a char" : kind == K_Word ? "a word" : "a bool",
        coerceKindName(v.kind));
    fireError("ArgumentException", text);
    return Undef();
}
FIRE_FN Value guardKind(Value v, uint8_t kind, bool unitless, const char* what, Value unitlessText) {
    if (FIRE_LIKELY(v.kind == kind) && (!unitless || v.unit == 0) && (kind != K_Int || v.reserved == 0)) return v;
    return guardKindSlow(v, kind, unitless, what, unitlessText);
}

/* `defined int`, `defined float`, `defined bool`, `defined word`, `defined char` (SPEC 8.10b): undefined is an ArgumentException, a value of an enum becomes its number. */
FIRE_COLD FIRE_FN Value guardKindNNSlow(Value v, uint8_t kind, bool unitless, const char* what, Value unitlessText) {
    if (v.kind == K_Undefined) {
        char text[200];
        snprintf(text, sizeof text, "%s is %s and never undefined.", what,
            kind == K_Int ? "an int" : kind == K_Float ? "a float" : kind == K_Word ? "a word" : kind == K_Char ? "a char" : "a bool");
        fireError("ArgumentException", text);
        return Undef();
    }
    if (v.kind == K_Int) v.reserved = 0;
    if (kind == K_Word || kind == K_Char) {
        if (v.kind == kind) return v;
        char text[200];
        snprintf(text, sizeof text, "%s is %s, not %s.", what, kind == K_Word ? "a word" : "a char", coerceKindName(v.kind));
        fireError("ArgumentException", text);
        return Undef();
    }
    return guardKindSlow(v, kind, unitless, what, unitlessText);
}
FIRE_FN Value guardKindNN(Value v, uint8_t kind, bool unitless, const char* what, Value unitlessText) {
    if (FIRE_LIKELY(v.kind == kind) && (!unitless || v.unit == 0) && (kind != K_Int || v.reserved == 0)) return v;
    return guardKindNNSlow(v, kind, unitless, what, unitlessText);
}

/* A declaration `int` (not `int[32]`/`int[64]`): it holds the program's int - with `#intwidth 32`/`16` an int that keeps a wider width is cut when it goes in
 * (DeclaredKind.CutsWide of the VM; a narrow field stores 32 bits anyway). */
#ifdef FIRE_INT32
FIRE_FN Value intProgram(Value v) { if (v.kind == K_Int && v.wide) { v.i = FIRE_INT_CUT(v.i); v.wide = 0; } return v; }
#else
#define intProgram(v) (v)
#endif
/* A unit check of the generated code in place (CheckUnit): adaptUnit on the variable. `flags`: 1 only the dimension (`: any m`), 2 into a float. True when it threw. */
FIRE_FN Value adaptUnit(Value v, uint32_t unit, bool dimensionOnly, bool toFloat, Value expectedText);
FIRE_ALWAYS_INLINE FIRE_FN bool adaptSlot(Value* v, uint32_t unit, uint8_t flags, const Str* expectedText) {
    /* (the common case at once: a number already in that unit - nothing to convert; an int that has to become a float goes on) */
    if (FIRE_LIKELY(v->unit == unit && (v->kind == K_Float || (v->kind == K_Int && !(flags & 2)) || v->kind == K_Undefined))) return false;
    *v = adaptUnit(*v, unit, (flags & 1) != 0, (flags & 2) != 0, StrV(expectedText));
#ifdef FIRE_EXCEPTIONS
    return g_unwind.active;
#else
    return false;
#endif
}
/* The slow path of the check of a declared kind in the generated code (its fast path is inline: the kind, the unit, the enum, the width): the conversion or the
 * ArgumentException, in place. `flags`: 1 unitless, 2 `defined` (guardKindNN), 4 cut to the program's int. True when it threw. */
FIRE_COLD FIRE_FN bool guardSlot(Value* v, uint8_t kind, uint8_t flags, const char* what, const Str* unitlessText) {
    Value text = StrV(unitlessText);
    *v = (flags & 2) ? guardKindNN(*v, kind, (flags & 1) != 0, what, text) : guardKind(*v, kind, (flags & 1) != 0, what, text);
    if (flags & 4) *v = intProgram(*v);
#ifdef FIRE_EXCEPTIONS
    return g_unwind.active;
#else
    return false;
#endif
}
/* The same for the generated code, by value: `v = guardSlotV(v, ...)` and then FIRE_UW. The slot's address does not leave the function, so the compiler keeps
 * the variable in registers - with guardSlot(&v) it stays in memory, and in a loop that reads it right after a call (foreach over a List<int>: GetCurrent,
 * the check, the sum) that costs half again the time of the loop (docs/BENCHMARKS.md "Teil 5"). */
FIRE_COLD FIRE_FN Value guardSlotV(Value v, uint8_t kind, uint8_t flags, const char* what, const Str* unitlessText) {
    (void)guardSlot(&v, kind, flags, what, unitlessText);
    return v;
}
/* A float declaration that takes every unit (`#any`): a whole number becomes a float, the unit stays. */
FIRE_FN Value intToFloat(Value v) { return v.kind == K_Int ? Float((Real)v.i, v.unit) : v.kind == K_Word ? Float(wordReal(v)) : v; }

/* CheckUnit (Value.AdaptToUnit): a declaration with a unit takes `v` - a value of the same dimension is converted into `unit`, `undefined` takes it; with
 * `dimensionOnly` (`: any m`) every unit of that dimension is taken as it is; with `toFloat` (a float declaration) a whole number is converted as a float.
 * Another dimension is an UnitMismatchException, a whole number that does not fit any more after the conversion an OverflowException. Values without a unit
 * (strings, objects) are left alone. */
/* An array into a declaration with a unit (`float:km/h speeds[] = [...]`): each element (also of inner arrays) is converted where it is (Value.AdaptToUnit). */
FIRE_COLD FIRE_FN void adaptArrayUnit(Value v, uint32_t unit, bool dimensionOnly, bool toFloat, Value expectedText, int depth) {
    Value* items;
    uint32_t i, n;
    if (!leafAlive(v) || depth > 32) return;
    items = arrItems(arrOf(v));
    n = arrOf(v)->length;
    for (i = 0; i < n; i++) {
        Value e = items[i];
        if (e.kind == K_Array) adaptArrayUnit(e, unit, dimensionOnly, toFloat, expectedText, depth + 1);
        else if (e.kind == K_Int || e.kind == K_Float || e.kind == K_Undefined) {
            e = adaptUnit(e, unit, dimensionOnly, toFloat, expectedText);
            if (g_unwind.active) return;
            items[i] = e;
        }
        if (g_unwind.active) return;
    }
}

FIRE_FN Value adaptUnit(Value v, uint32_t unit, bool dimensionOnly, bool toFloat, Value expectedText) {
    double converted;
    if (FIRE_UNLIKELY(v.kind == K_Array)) { adaptArrayUnit(v, unit, dimensionOnly, toFloat, expectedText, 0); return v; }
    if (toFloat && v.kind == K_Word) v = Float(wordReal(v));   /* a word into a float declaration: its unsigned value (without a unit) */
    if (!(v.kind == K_Int || v.kind == K_Float || v.kind == K_Undefined)) return v;
    if (toFloat && v.kind == K_Int) v = Float((Real)v.i, v.unit);   /* a float declaration: a whole number becomes one (`float f = 3` holds 3.0) */
    if (unitEq(v.unit, unit)) { if (!dimensionOnly && !unitSameLabel(v.unit, unit)) v.unit = unit; return v; }   /* (printed with the unit of the declaration) */
    if (v.kind == K_Undefined) { if (!dimensionOnly) v.unit = unit; return v; }
    /* a unit that becomes a plain number (dB) stored without a unit, and a plain number stored in such a unit */
    if (!dimensionOnly && ((unitIsUnitless(unit) && g_ud[v.unit].ulconv >= 0) || (unitIsUnitless(v.unit) && g_ud[unit].ulconv >= 0))) {
        double x, plain = v.kind == K_Int ? (double)v.i : (double)v.f;
        bool toPlain = unitIsUnitless(unit);
        if (!unitCallConv(toPlain ? v.unit : unit, toPlain, plain, &x, true)) return v;
        if (v.kind == K_Float) return Float((Real)x, unit);
        return Int((int64_t)nearbyint(x), unit);
    }
    if (FIRE_UNLIKELY(!unitCompatible(v.unit, unit))) { unitMismatch(v, expectedText); return v; }
    if (dimensionOnly) return v;
    if (!unitLinear(v.unit) || !unitLinear(unit)) {
        if (!unitConvert(v.kind == K_Int ? (double)v.i : (double)v.f, v.unit, unit, &converted)) return v;
        if (v.kind == K_Float) return Float((Real)converted, unit);
        converted = nearbyint(converted);
    } else {
        double factor = unitFactor(v.unit, unit);
        if (v.kind == K_Float) return Float((Real)((double)v.f * factor), unit);
        converted = nearbyint((double)v.i * factor);
    }
    if (FIRE_UNLIKELY(fabs(converted) >= 9.2e18)) {
#ifndef FIRE_LIBRARY
        fireError("OverflowException", "A whole number does not fit any more after the conversion into the unit of its declaration.");
#else
        fatal("A whole number does not fit any more after the conversion into the unit of its declaration.");
#endif
        return v;
    }
    return Int((int64_t)converted, unit);
}

/* The byte order of the machine, found out at run time (a 16-bit 1 starts with its low byte in little-endian memory). */
FIRE_FN bool hostLittle(void) { uint16_t one = 1; return *(uint8_t*)&one == 1; }

/* A buffer of `length` elements of `elem` bytes (1: a byte buffer; FIRE_WORD_ELEM: a buffer of machine words), all 0. The data is aligned for a word. */
FIRE_FN Buf* allocBufOr(uint32_t length, uint8_t elem, OwnList* list, bool soft) {
    size_t head = (sizeof(Buf) + 7u) & ~(size_t)7u;
    Buf* b = (Buf*)dataAllocZero(head, length, elem);
    if (FIRE_UNLIKELY(!b)) { if (soft) return NULL; allocFailed(); }
    b->h.okind = O_Buffer;
    b->h.flags = 0;
    b->length = length;
    b->little = hostLittle() ? 1 : 0;
    b->elem = elem;
    b->data = (uint8_t*)b + head;
    slotAcquire(&b->h);
    ownLink(list, &b->h);
    return b;
}
FIRE_FN Buf* allocBufOf(uint32_t length, uint8_t elem, OwnList* list) { return allocBufOr(length, elem, list, false); }
FIRE_FN Buf* allocBuf(uint32_t length, OwnList* list) { return allocBufOf(length, 1, list); }
/* A copy of a buffer (its elements, its byte order) owned by `list`. */
FIRE_FN Buf* bufCopy(const Buf* src, OwnList* list) {
    Buf* c = allocBufOf(src->length, src->elem, list);
    if (src->length) dataCopy(c->data, src->data, (uint32_t)((uint64_t)src->length * src->elem));
    c->little = src->little;
    return c;
}

#ifdef FIRE_LIBRARY
/* A buffer value over memory of the caller (the virtual machine hands its byte buffers to a package library without copying): the natives read and write the
 * bytes in place. The memory is not ours: it is neither freed nor moved while the call runs. */
FIRE_FN Buf* allocBufExternal(uint8_t* data, uint32_t length, OwnList* list) {
    Buf* b = (Buf*)fire_malloc(sizeof(Buf));
    if (FIRE_UNLIKELY(!b)) allocFailed();
    b->h.okind = O_Buffer;
    b->h.flags = 0;
    b->length = length;
    b->little = hostLittle() ? 1 : 0;
    b->elem = 1;
    b->data = data;
    slotAcquire(&b->h);
    ownLink(list, &b->h);
    return b;
}
#endif

/* ---------------------------------------------------------------------------------------------------------------------
 * Strings
 * --------------------------------------------------------------------------------------------------------------------- */
/* Calls the ToString() method of the object's class if it has one (the result is a string value created in `list`; the descriptor of the class). */
FIRE_RT_FN bool userToString(Value object, OwnList* list, Value* result);

/* The name of the class with this id ("?" for none; the descriptor of the class). */
FIRE_RT_FN const char* className(uint32_t cls);

/* The characters of a value as `+` and `$"..."` append them (Value.ToString()). */
typedef struct Piece {
    const fire_char16* p;
    uint32_t n;
    fire_char16 buf[80];
} Piece;

FIRE_FN uint32_t widenAscii(const char* s, uint32_t n, fire_char16* out) {
    uint32_t i;
    for (i = 0; i < n; i++) out[i] = (fire_char16)(unsigned char)s[i];
    return n;
}

/* UTF-8 -> UTF-16 (unit symbols such as "µm"); returns the number of UTF-16 units written. */
FIRE_FN uint32_t utf8ToUtf16(const char* s, fire_char16* out, uint32_t cap) {
    uint32_t n = 0;
    while (*s && n + 2 < cap) {
        unsigned c = (unsigned char)*s++;
        uint32_t cp;
        if (c < 0x80) cp = c;
        else if ((c >> 5) == 6 && *s) cp = ((c & 0x1F) << 6) | ((unsigned char)*s++ & 0x3F);
        else if ((c >> 4) == 14 && s[0] && s[1]) { cp = ((c & 0x0F) << 12) | (((unsigned char)s[0] & 0x3F) << 6) | ((unsigned char)s[1] & 0x3F); s += 2; }
        else if ((c >> 3) == 30 && s[0] && s[1] && s[2]) { cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)((unsigned char)s[0] & 0x3F) << 12) | ((uint32_t)((unsigned char)s[1] & 0x3F) << 6) | ((unsigned char)s[2] & 0x3F); s += 3; }
        else cp = 0xFFFD;
        if (cp >= 0x10000) { cp -= 0x10000; out[n++] = (fire_char16)(0xD800 + (cp >> 10)); out[n++] = (fire_char16)(0xDC00 + (cp & 0x3FF)); }
        else out[n++] = (fire_char16)cp;
    }
    return n;
}

FIRE_FN void setPiece(Piece* out, const char* ascii) {
    out->n = widenAscii(ascii, (uint32_t)strlen(ascii), out->buf);
    out->p = out->buf;
}

/* The text of a value of an enum (Values.EnumType.Format): the name of its member; for a flag enum the names of the flags it combines ("a, b"); otherwise the
 * number. Returns the length (at most `cap - 1`; a long list of flags is cut). */
FIRE_FN size_t enumFormat(Value v, char* out, size_t cap) {
    const FireEnum* e = enumOf(v);
    uint32_t i;
    size_t n = 0;
    int64_t rest = v.i;
    if (e) {
        for (i = 0; i < e->count; i++) if (e->members[i].value == v.i) return (size_t)snprintf(out, cap, "%s", e->members[i].name) < cap ? strlen(out) : cap - 1;
        if (e->flags && v.i != 0) {
            out[0] = 0;
            for (i = 0; i < e->count; i++) {
                int64_t f = e->members[i].value;
                if (f == 0 || (f & (f - 1)) != 0 || (v.i & f) != f) continue;
                n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, "%s%s", n ? ", " : "", e->members[i].name);
                if (n >= cap) n = cap - 1;
                rest &= ~f;
            }
            if (rest == 0 && n > 0) return n;
        }
    }
    n = (size_t)snprintf(out, cap, "%lld", (long long)v.i);
    return n < cap ? n : cap - 1;
}

/* A whole number as decimal UTF-16 text (what "%lld" writes), without the detour through snprintf and a widening copy: `out` takes up to 20 characters.
 * Returns the number of characters. */
FIRE_FN uint32_t int64ToChars(int64_t value, fire_char16* out) {
    fire_char16 rev[20];
    uint64_t u = value < 0 ? (uint64_t)0 - (uint64_t)value : (uint64_t)value;
    uint32_t n = 0, k = 0;
    do { rev[n++] = (fire_char16)('0' + (unsigned)(u % 10u)); u /= 10u; } while (u != 0);
    if (value < 0) out[k++] = (fire_char16)'-';
    while (n > 0) out[k++] = rev[--n];
    return k;
}

/* An object of `Exception` or a class derived from it (FireClassDesc.flags 2), and its text `Class: message` (a string of `list`). */
FIRE_FN bool fire_isExceptionObj(const Obj* o);
FIRE_FN Value fire_exceptionText(Value v, OwnList* list);
FIRE_FN void pieceOf(Value v, Piece* out, OwnList* list) {
    char tmp[64];
    switch (v.kind) {
        case K_String: out->p = strOf(v)->data; out->n = strOf(v)->length; return;
        case K_Char: out->buf[0] = (fire_char16)v.i; out->p = out->buf; out->n = 1; return;
        case K_Bool: setPiece(out, v.i ? "True" : "False"); return;
        case K_Int: {
            int n;
            if (FIRE_UNLIKELY(v.reserved != 0) && enumOf(v)) { char text[64]; n = (int)enumFormat(v, text, sizeof text); out->n = widenAscii(text, (uint32_t)n, out->buf); break; }
            (void)n;
            out->n = int64ToChars(v.i, out->buf);
            break;
        }
        case K_Float: out->n = widenAscii(tmp, (uint32_t)formatReal(v.f, tmp), out->buf); break;
        case K_Word: out->n = widenAscii(tmp, (uint32_t)snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)v.w), out->buf); break;   /* (unsigned) */
        case K_Undefined: setPiece(out, "undefined"); if (v.unit && !unitIsUnitless(v.unit)) { out->buf[out->n++] = (fire_char16)':'; } break;
        case K_Class: {
            Value text;
            text.kind = K_Undefined; FIRE_PAD0(text) text.reserved = 0; text.unit = 0; text.i = 0;   /* (the compiler cannot see that userToString sets it) */
            if (userToString(v, list, &text)) {
                if (FIRE_UNLIKELY(g_unwind.active || text.kind != K_String)) { out->p = out->buf; out->n = 0; return; }   /* ToString() threw */
                out->p = strOf(text)->data; out->n = strOf(text)->length;
            }
            else if (!leafAlive(v)) { destroyedError(v); out->p = out->buf; out->n = 0; return; }   /* (a destroyed object: the DestroyedException, like every other use of it) */
            else if (fire_isExceptionObj(asObj(v))) {   /* an exception: `Class: message` (docs/spec/STACKTRACE.md - without its trace) */
                Value text2 = fire_exceptionText(v, list);
                out->p = strOf(text2)->data; out->n = strOf(text2)->length;
            }
            else {
                char t[80];
                int n = snprintf(t, sizeof t, "<object %s>", className(asObj(v)->cls));
                if (n >= (int)sizeof t) n = (int)sizeof t - 1;
                out->p = out->buf;
                out->n = widenAscii(t, (uint32_t)n, out->buf);
            }
            return;
        }
        case K_Lambda: setPiece(out, "<lambda>"); return;
        case K_PtrVar: case K_PtrByte: case K_PtrElem: case K_PtrField: setPiece(out, "<pointer>"); return;
        case K_Array: setPiece(out, "<array>"); return;
        case K_Buffer: {
            int n = snprintf(tmp, sizeof tmp, bufOf(v)->elem != 1 ? "<buffer %u words>" : "<buffer %u bytes>", (unsigned)bufOf(v)->length);
            out->n = widenAscii(tmp, (uint32_t)n, out->buf);
            break;
        }
        default: setPiece(out, "?"); return;
    }
    out->p = out->buf;
    if (v.unit && (v.kind == K_Int || v.kind == K_Float || v.kind == K_Undefined) && !unitIsUnitless(v.unit))
        out->n += utf8ToUtf16(g_ud[v.unit].name, out->buf + out->n, 80 - out->n);
}

/* `a + b` when one side is a string: the other side is appended as its text. */
FIRE_FN Value concat(Value a, Value b, OwnList* list) {
    Piece pa, pb;
    Str* r;
    fire_char16* d;
    pieceOf(a, &pa, list);
    pieceOf(b, &pb, list);
    r = allocStrOr((uint64_t)pa.n + pb.n, list);
    if (FIRE_UNLIKELY(!r)) return strTooLong((uint64_t)pa.n + pb.n);
    d = strChars(r);
    memcpy(d, pa.p, pa.n * sizeof(fire_char16));
    memcpy(d + pa.n, pb.p, pb.n * sizeof(fire_char16));
    return StrV(r);
}

/* The text of any value as a new string (`$"{x}"` without a format). */
FIRE_FN Value toStringValue(Value v, OwnList* list) {
    Piece p;
    Str* r;
    if (v.kind == K_String) return v;
    pieceOf(v, &p, list);
    r = allocStr(p.n, list);
    memcpy(strChars(r), p.p, p.n * sizeof(fire_char16));
    return StrV(r);
}

/* A declaration `string` (DECISIONS D14, DeclaredKind.StringKind): what goes in becomes its text - `x.ToString()`: an object's own ToString() (fire code, its
 * exception propagates: the unwinding flag), `"" + x` for the other values, the bytes of a buffer; undefined stays. The new string is a temporary of the pool
 * (the store that follows counts it). The test of what needs nothing (a string, undefined) is inline in the generated code. */
FIRE_FN Value bufToString(Value v, OwnList* list);
FIRE_COLD FIRE_FN Value guardStr(Value v) {
    if (v.kind == K_String || v.kind == K_Undefined) return v;
    if (v.kind == K_Buffer) return bufToString(v, NULL);
    return toStringValue(v, NULL);
}
/* ... in place; true when ToString() threw. */
FIRE_COLD FIRE_FN bool guardStrSlot(Value* v) {
    *v = guardStr(*v);
#ifdef FIRE_EXCEPTIONS
    return g_unwind.active;
#else
    return false;
#endif
}

FIRE_COLD FIRE_FN Value addSlow(Value a, Value b, OwnList* list) {
    if (isPtr(a) && b.kind == K_Int) return ptrOffset(a, b.i);
    if (a.kind == K_String || b.kind == K_String) return concat(a, b, list);
    if (isNumeric(a) && isNumeric(b)) return addUnits(a, b);
    if (a.kind == K_Word || b.kind == K_Word) return wordOp(W_ADD, a, b);
    if (charOperands(&a, &b)) return add(a, b);
    return opFailed(a, b);
}

/* `+` for operands that may be strings (the generator uses `add` where both are known to be numbers). */
FIRE_FN Value addR(Value a, Value b, OwnList* list) {
    if (FIRE_LIKELY(a.unit == b.unit)) {
        if (a.kind == K_Int && b.kind == K_Int) return IntOp((int64_t)((uint64_t)a.i + (uint64_t)b.i), a.unit, a, b);
        if (isNumeric(a) && isNumeric(b)) return Float(toR(a) + toR(b), a.unit);
    }
    return addSlow(a, b, list);
}

/* ---- Unicode helpers (Basic Latin, Latin-1, Greek and Cyrillic; everything else is left alone) ------------------------- */
FIRE_FN bool isWhiteC(uint32_t c) {
    return c == 0x20 || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
           c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
FIRE_FN uint32_t toUpperC(uint32_t c) {
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c < 0xB5) return c;
    if (c == 0xB5) return 0x39C;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
    if (c == 0xFF) return 0x178;
    if (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) return c - 32;
    if (c == 0x3C2) return 0x3A3;
    if (c == 0x3AC) return 0x386;
    if (c >= 0x3AD && c <= 0x3AF) return c - 37;
    if (c == 0x3CC) return 0x38C;
    if (c == 0x3CD || c == 0x3CE) return c - 63;
    if (c >= 0x430 && c <= 0x44F) return c - 32;
    if (c >= 0x450 && c <= 0x45F) return c - 80;
    return c;
}
FIRE_FN uint32_t toLowerC(uint32_t c) {
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c < 0xC0) return c;
    if (c <= 0xDE && c != 0xD7) return c + 32;
    if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) return c + 32;
    if (c == 0x386) return 0x3AC;
    if (c >= 0x388 && c <= 0x38A) return c + 37;
    if (c == 0x38C) return 0x3CC;
    if (c == 0x38E || c == 0x38F) return c + 63;
    if (c >= 0x410 && c <= 0x42F) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    return c;
}
FIRE_FN bool isLetterC(uint32_t c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return true;
    if (c < 0xAA) return false;
    if (c == 0xAA || c == 0xB5 || c == 0xBA) return true;
    if (c >= 0xC0 && c <= 0x24F) return c != 0xD7 && c != 0xF7;
    if (c >= 0x370 && c <= 0x3FF) return c != 0x37E && c != 0x387 && c != 0x375 && c != 0x384 && c != 0x385;
    return (c >= 0x400 && c <= 0x481) || (c >= 0x48A && c <= 0x52F);
}

/* ---- The string methods of the prelude (`class extends string`), see StringMethods.cs --------------------------------- */
typedef struct Chars {
    const fire_char16* sp;
    uint32_t n;
    fire_char16 one;
    bool isChar;
} Chars;
/* The characters (a single char lives inside the struct, so take the pointer from the copy you keep). */
FIRE_FN const fire_char16* charsPtr(const Chars* c) { return c->isChar ? &c->one : c->sp; }
/* A `string` or `char` argument as characters (the VM's Text()). */
FIRE_FN Chars charsOf(Value v) {
    Chars c;
    c.sp = NULL; c.one = 0; c.isChar = false; c.n = 0;
    if (v.kind == K_Char) { c.one = (fire_char16)v.i; c.isChar = true; c.n = 1; }
    else if (v.kind == K_String) { c.sp = strOf(v)->data; c.n = strOf(v)->length; }
    else { kindError("A string or char was expected, not %s.", v.kind); c.isChar = true; }   /* (the VM's ArgumentException; no characters - the method's result is not used, the exception unwinds) */
    return c;
}

FIRE_FN int64_t findFrom(const fire_char16* s, uint32_t len, const fire_char16* v, uint32_t vn, uint32_t start) {
    uint32_t i;
    if (vn == 0) return start;
    if (vn > len) return -1;
    for (i = start; i + vn <= len; i++)
        if (memcmp(s + i, v, vn * sizeof(fire_char16)) == 0) return i;
    return -1;
}

FIRE_FN Value newStrFrom(const fire_char16* p, uint32_t n, OwnList* list) {
    Str* r = allocStr(n, list);
    if (n > 0) memcpy(strChars(r), p, n * sizeof(fire_char16));   /* (an empty one may come without characters: p NULL - JSON's "") */
    return StrV(r);
}

/* ---- `StringBuilder` of the prelude (StringMethods.cs: StringBuilderSource, the VM: StringBuilderMethods) ------------------------------------------------
 * `__SbCall(op, data, value)`: the text of a StringBuilder lives in ONE byte buffer `data` of the object - FIRE_SB_HEAD bytes (the number of characters as a
 * uint32, the rest reserved), then the characters (UTF-16, the byte order of the machine). The buffer is an ordinary one (copies, handover, the debugger
 * see bytes); it never grows in place: when a text does not fit, FIRE_SB_APPEND says how big the next one must be and the prelude replaces it.
 *   FIRE_SB_APPEND: 0 - appended; > 0 - nothing appended: the bytes a buffer needs that takes it (at least twice the current one); -1 - nothing
 *                   appended: an object (its text is its ToString(), a call of the program) - the prelude passes `"" + value`.
 *   FIRE_SB_MOVE:   `value` is the old buffer: its text into `data` (a new, bigger one).
 *   FIRE_SB_LENGTH, FIRE_SB_CLEAR, FIRE_SB_TEXT (the text as a string). */
enum { FIRE_SB_APPEND = 1, FIRE_SB_MOVE = 2, FIRE_SB_LENGTH = 3, FIRE_SB_CLEAR = 4, FIRE_SB_TEXT = 5 };
enum { FIRE_SB_HEAD = 8 };
FIRE_COLD FIRE_FN Value sbBad(void) { return fireError("ArgumentException", "__SbCall expects the buffer of a StringBuilder."); }
/* The buffer of a StringBuilder (NULL after the error: not one), its size in bytes and the number of characters in it. */
FIRE_FN Buf* sbBuf(Value data, uint32_t* cap, uint32_t* len) {
    Buf* b;
    if (FIRE_UNLIKELY(data.kind != K_Buffer)) { sbBad(); return NULL; }
    if (FIRE_UNLIKELY(!leafAlive(data))) { destroyedError(data); return NULL; }
    b = bufOf(data);
    *cap = bufSize(b);
    if (FIRE_UNLIKELY(b->elem != 1 || *cap < FIRE_SB_HEAD)) { sbBad(); return NULL; }
    memcpy(len, b->data, sizeof(uint32_t));
    if (FIRE_UNLIKELY(*len > (*cap - FIRE_SB_HEAD) / sizeof(fire_char16))) { sbBad(); return NULL; }
    return b;
}
FIRE_FN Value sbCall(int64_t op, Value data, Value value, OwnList* list) {
    uint32_t cap = 0, len = 0, n;
    Buf* b = sbBuf(data, &cap, &len);
    fire_char16* chars;
    if (FIRE_UNLIKELY(!b)) return Undef();
    chars = (fire_char16*)(void*)(b->data + FIRE_SB_HEAD);
    switch (op) {
        case FIRE_SB_APPEND: {
            Piece piece;
            const fire_char16* p;
            uint64_t need;
            if (value.kind == K_Int && value.reserved == 0 && value.unit == 0) {
                /* (a plain whole number - the common case: its digits straight into the buffer) */
                if (FIRE_LIKELY((cap - FIRE_SB_HEAD) / sizeof(fire_char16) - len >= 20)) {
                    len += int64ToChars(value.i, chars + len);
                    memcpy(b->data, &len, sizeof(uint32_t));
                    return Int(0, 0);
                }
                n = int64ToChars(value.i, piece.buf); p = piece.buf;
            }
            else if (value.kind == K_String) { p = strOf(value)->data; n = strOf(value)->length; }
            else if (value.kind == K_Char || value.kind == K_Bool || value.kind == K_Int || value.kind == K_Float || value.kind == K_Word || value.kind == K_Undefined) {
                pieceOf(value, &piece, list); p = piece.p; n = piece.n;
            }
            else return Int(-1, 0);
            need = (uint64_t)FIRE_SB_HEAD + ((uint64_t)len + n) * sizeof(fire_char16);
            if (FIRE_UNLIKELY(need > cap)) {
                uint64_t twice = (uint64_t)cap * 2u;
                if (need > 0x7FFFFFF0u) {   /* (a buffer above 2147483647 bytes: the OutOfMemoryException, as `new byte[n]`) */
                    char text[140];
                    snprintf(text, sizeof text, "The text of a StringBuilder of %llu characters is longer than its buffer can hold (at most 2147483647 bytes).",
                        (unsigned long long)((uint64_t)len + n));
                    return fireError("OutOfMemoryException", text);
                }
                if (twice > 0x7FFFFFF0u) twice = 0x7FFFFFF0u;
                return Int((FireInt)(need > twice ? need : twice), 0);
            }
            if (n > 0) memcpy(chars + len, p, n * sizeof(fire_char16));
            len += n;
            memcpy(b->data, &len, sizeof(uint32_t));
            return Int(0, 0);
        }
        case FIRE_SB_MOVE: {
            uint32_t oldCap = 0, oldLen = 0;
            Buf* old = sbBuf(value, &oldCap, &oldLen);
            if (FIRE_UNLIKELY(!old)) return Undef();
            if (FIRE_UNLIKELY((uint64_t)FIRE_SB_HEAD + (uint64_t)oldLen * sizeof(fire_char16) > cap)) return sbBad();
            if (old != b) dataCopy(b->data, old->data, (uint32_t)(FIRE_SB_HEAD + (uint64_t)oldLen * sizeof(fire_char16)));   /* (dataCopy: a block beyond a 16-bit size_t) */
            return Undef();
        }
        case FIRE_SB_LENGTH: return Int((FireInt)len, 0);
        case FIRE_SB_CLEAR: len = 0; memcpy(b->data, &len, sizeof(uint32_t)); return Undef();
        case FIRE_SB_TEXT: return newStrFrom(chars, len, list);
        default: return sbBad();
    }
}

/* Numbers from text (StringMethods.ParseInt/ParseFloat - the same rules): spaces at both ends, a sign, then for an int digits (also `0x`/`0b`) with `_` only
 * between two digits; for a float digits, an optional fraction and exponent. */
FIRE_FN bool numSpace(fire_char16 c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
FIRE_FN void numBody(const fire_char16* s, uint32_t len, uint32_t* start, uint32_t* end, bool* negative) {
    uint32_t i = 0, e = len;
    while (i < e && numSpace(s[i])) i++;
    while (e > i && numSpace(s[e - 1])) e--;
    *negative = false;
    if (i < e && (s[i] == '+' || s[i] == '-')) { *negative = s[i] == '-'; i++; }
    *start = i; *end = e;
}
FIRE_FN bool parseIntText(const fire_char16* s, uint32_t len, int64_t* out) {
    uint32_t i, end, k;
    bool negative;
    uint64_t radix = 10, magnitude = 0, limit;
    numBody(s, len, &i, &end, &negative);
    if (end - i > 2 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) { radix = 16; i += 2; }
    else if (end - i > 2 && s[i] == '0' && (s[i + 1] == 'b' || s[i + 1] == 'B')) { radix = 2; i += 2; }
    if (i >= end) return false;
    limit = negative ? 9223372036854775808ull : 9223372036854775807ull;
    for (k = i; k < end; k++) {
        fire_char16 c = s[k];
        uint64_t digit;
        if (c == '_' && k > i && k + 1 < end && s[k + 1] != '_') continue;
        digit = c >= '0' && c <= '9' ? (uint64_t)(c - '0') : c >= 'a' && c <= 'f' ? (uint64_t)(c - 'a' + 10) : c >= 'A' && c <= 'F' ? (uint64_t)(c - 'A' + 10) : 99;
        if (digit >= radix) return false;
        if (magnitude > (limit - digit) / radix) return false;
        magnitude = magnitude * radix + digit;
    }
    *out = negative ? (int64_t)(0ull - magnitude) : (int64_t)magnitude;
    return true;
}
FIRE_FN bool fire_isDigit16(fire_char16 c) { return c >= '0' && c <= '9'; }
/* A run of digits (with `_` between two of them) from `*p` into `clean`. */
FIRE_FN void fire_digitRun(const fire_char16* s, uint32_t end, uint32_t* p, char* clean, uint32_t* n, uint32_t* digits) {
    uint32_t start = *p;
    while (*p < end && *n < 380 && (fire_isDigit16(s[*p]) || (s[*p] == '_' && *p > start && *p + 1 < end && fire_isDigit16(s[*p + 1])))) {
        if (s[*p] != '_') { clean[(*n)++] = (char)s[*p]; (*digits)++; }
        (*p)++;
    }
}
FIRE_FN bool parseFloatText(const fire_char16* s, uint32_t len, double* out) {
    uint32_t i, end, n = 0, digits = 0, p;
    bool negative;
    char clean[400];
    double v;
    numBody(s, len, &i, &end, &negative);
    p = i;
    fire_digitRun(s, end, &p, clean, &n, &digits);
    if (p < end && s[p] == '.') { clean[n++] = '.'; p++; fire_digitRun(s, end, &p, clean, &n, &digits); }
    if (digits == 0) return false;
    if (p < end && (s[p] == 'e' || s[p] == 'E')) {
        uint32_t before;
        clean[n++] = 'e'; p++;
        if (p < end && (s[p] == '+' || s[p] == '-')) clean[n++] = (char)s[p++];
        before = digits;
        fire_digitRun(s, end, &p, clean, &n, &digits);
        if (digits == before) return false;
    }
    if (p != end) return false;
    clean[n] = 0;
    v = strtod(clean, NULL);
    *out = negative ? -v : v;
    return true;
}
/* StringMethods.SplitUnit: a number followed by a unit (`"5mm"`, `"-2.5 km/h"`): the first place where a letter starts a unit text (unitOfText) and the
 * text in front of it is a number (spaces between them are allowed). */
FIRE_FN bool splitNumberUnit(const fire_char16* s, uint32_t len, bool isFloat, int64_t* whole, double* number, uint32_t* unit) {
    uint32_t start = 0, end = len, k;
    while (start < end && numSpace(s[start])) start++;
    while (end > start && numSpace(s[end - 1])) end--;
    for (k = start + 1; k < end; k++) {
        if (!unitIsLetter(s[k])) continue;
        if (isFloat ? !parseFloatText(s + start, k - start, number) : !parseIntText(s + start, k - start, whole)) continue;
        if (unitOfText(s + k, end - k, unit)) return true;
    }
    return false;
}
/* `'text' is not a number.` as the ArgumentException of ToInt/ToFloat. */
FIRE_FN Value numberTextError(Value text, const char* tail) {
    char utf8[300];
    char message[340];
    uint32_t n = 0, i;
    const Str* t = strOf(text);
    for (i = 0; i < t->length && n + 4 < 240; i++) {
        uint32_t c = t->data[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < t->length) { c = 0x10000 + ((c - 0xD800) << 10) + (t->data[i + 1] - 0xDC00); i++; }
        if (c < 0x80) utf8[n++] = (char)c;
        else if (c < 0x800) { utf8[n++] = (char)(0xC0 | (c >> 6)); utf8[n++] = (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { utf8[n++] = (char)(0xE0 | (c >> 12)); utf8[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); utf8[n++] = (char)(0x80 | (c & 0x3F)); }
        else { utf8[n++] = (char)(0xF0 | (c >> 18)); utf8[n++] = (char)(0x80 | ((c >> 12) & 0x3F)); utf8[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); utf8[n++] = (char)(0x80 | (c & 0x3F)); }
    }
    utf8[n] = 0;
    snprintf(message, sizeof message, "'%s%s", utf8, tail);
    return fireError("ArgumentException", message);
}
/* `__StringCall(id, text, args...)`: the methods of `string`. `argc` counts the arguments after the text. */
FIRE_FN Value stringCall(int64_t method, Value text, int argc, Value a0, Value a1, OwnList* list) {
    const fire_char16* s;
    uint32_t len;
    if (text.kind != K_String) fatal("The string method was called on something that is not a string.");
    s = strOf(text)->data;
    len = strOf(text)->length;
    switch ((int)method) {
        case 1: {  /* IndexOf(value[, start]) */
            Chars v = charsOf(a0);
            int64_t start = argc == 2 ? a1.i : 0;
            if (start < 0 || start > (int64_t)len) return indexError("String index", start, len);
            return Int(findFrom(s, len, charsPtr(&v), v.n, (uint32_t)start));
        }
        case 2: {  /* LastIndexOf(value[, start]) */
            Chars v = charsOf(a0);
            int64_t start = argc == 2 ? a1.i : (int64_t)len - 1, i;
            if (len == 0) return Int(v.n == 0 ? 0 : -1);
            if (start < 0 || start >= (int64_t)len) return indexError("String index", start, len);
            if (v.n == 0) return Int(start + 1);
            for (i = start - (int64_t)v.n + 1; i >= 0; i--)
                if (memcmp(s + i, charsPtr(&v), v.n * sizeof(fire_char16)) == 0) return Int(i);
            return Int(-1);
        }
        case 3: {  /* Substring(start[, count]) */
            int64_t start = a0.i, count;
            if (start < 0 || start > (int64_t)len) return indexError("String index", start, len);
            count = argc == 2 ? a1.i : (int64_t)len - start;
            if (count < 0 || count > (int64_t)len - start) return indexError("String index", start + count, len);
            if (start == 0 && count == (int64_t)len) return text;
            return newStrFrom(s + start, (uint32_t)count, list);
        }
        case 4: {  /* CharAt(index) */
            if (a0.i < 0 || a0.i >= (int64_t)len) return indexError("String index", a0.i, len);
            return Char(s[a0.i]);
        }
        case 5: { Chars v = charsOf(a0); return Bool(findFrom(s, len, charsPtr(&v), v.n, 0) >= 0); }
        case 6: { Chars v = charsOf(a0); return Bool(v.n <= len && memcmp(s, charsPtr(&v), v.n * sizeof(fire_char16)) == 0); }
        case 7: { Chars v = charsOf(a0); return Bool(v.n <= len && memcmp(s + len - v.n, charsPtr(&v), v.n * sizeof(fire_char16)) == 0); }
        case 8: case 9: {  /* ToUpper / ToLower */
            Str* r = allocStr(len, list);
            fire_char16* d = strChars(r);
            uint32_t i;
            for (i = 0; i < len; i++) d[i] = (fire_char16)(method == 8 ? toUpperC(s[i]) : toLowerC(s[i]));
            return StrV(r);
        }
        case 10: case 11: case 12: {  /* Trim / TrimStart / TrimEnd */
            uint32_t b = 0, e = len;
            if (method != 12) while (b < e && isWhiteC(s[b])) b++;
            if (method != 11) while (e > b && isWhiteC(s[e - 1])) e--;
            if (b == 0 && e == len) return text;
            return newStrFrom(s + b, e - b, list);
        }
        case 13: {  /* Replace(old, new): every occurrence, an empty `old` changes nothing */
            Chars o = charsOf(a0), w = charsOf(a1);
            uint32_t count = 0, from = 0;
            int64_t i;
            Str* r;
            fire_char16* d;
            if (o.n == 0) return text;
            for (i = findFrom(s, len, charsPtr(&o), o.n, 0); i >= 0; i = findFrom(s, len, charsPtr(&o), o.n, (uint32_t)i + o.n)) count++;
            if (count == 0) return text;
            {
                uint64_t total = (uint64_t)len - (uint64_t)count * o.n + (uint64_t)count * w.n;
                r = allocStrOr(total, list);
                if (FIRE_UNLIKELY(!r)) return strTooLong(total);
            }
            d = strChars(r);
            for (i = findFrom(s, len, charsPtr(&o), o.n, 0); i >= 0; i = findFrom(s, len, charsPtr(&o), o.n, from)) {
                memcpy(d, s + from, (uint32_t)(i - from) * sizeof(fire_char16)); d += (uint32_t)i - from;
                memcpy(d, charsPtr(&w), w.n * sizeof(fire_char16)); d += w.n;
                from = (uint32_t)i + o.n;
            }
            memcpy(d, s + from, (len - from) * sizeof(fire_char16));
            return StrV(r);
        }
        case 14: {  /* Split(separator): an array of the parts, empty parts kept; an empty separator gives the whole string */
            Chars sep = charsOf(a0);
            uint32_t parts = 1, from = 0, k = 0;
            int64_t i;
            Arr* arr;
            Value last;
            if (sep.n > 0)
                for (i = findFrom(s, len, charsPtr(&sep), sep.n, 0); i >= 0; i = findFrom(s, len, charsPtr(&sep), sep.n, (uint32_t)i + sep.n)) parts++;
            arr = allocArr(parts, list);
            if (sep.n > 0)
                for (i = findFrom(s, len, charsPtr(&sep), sep.n, 0); i >= 0; i = findFrom(s, len, charsPtr(&sep), sep.n, from)) {
                    Value part = newStrFrom(s + from, (uint32_t)i - from, list);
                    arrItems(arr)[k++] = part; retain(part);
                    from = (uint32_t)i + sep.n;
                }
            last = (from == 0) ? text : newStrFrom(s + from, len - from, list);
            arrItems(arr)[k] = last; retain(last);
            return ArrV(arr);
        }
        case 15: case 16: {  /* PadLeft / PadRight(width[, fill]) */
            int64_t width = a0.i;
            fire_char16 fill = ' ';
            Str* r;
            fire_char16* d;
            uint32_t pad, i;
            if (width < 0) return indexError("String index", width, len);
            if (argc == 2) { Chars f = charsOf(a1); if (f.n > 0) fill = charsPtr(&f)[0]; }
            if (width <= (int64_t)len) return text;
            r = allocStrOr((uint64_t)width, list);   /* (a width above 2147483647: the OutOfMemoryException) */
            if (FIRE_UNLIKELY(!r)) return strTooLong((uint64_t)width);
            d = strChars(r);
            pad = (uint32_t)width - len;
            if (method == 15) { for (i = 0; i < pad; i++) d[i] = fill; memcpy(d + pad, s, len * sizeof(fire_char16)); }
            else { memcpy(d, s, len * sizeof(fire_char16)); for (i = 0; i < pad; i++) d[len + i] = fill; }
            return StrV(r);
        }
        case 17: case 19: {  /* ToInt / TryToInt */
            int64_t whole;
            double ignored;
            uint32_t unit;
            if (parseIntText(s, len, &whole)) return Int(whole);
            if (splitNumberUnit(s, len, false, &whole, &ignored, &unit)) return Int(whole, unit);
            if (method == 19) return Undef();
            return numberTextError(text, "' is not a whole number.");
        }
        case 18: case 20: {  /* ToFloat / TryToFloat */
            double number;
            int64_t ignored;
            uint32_t unit;
            if (parseFloatText(s, len, &number)) return Float((Real)number);
            if (splitNumberUnit(s, len, true, &ignored, &number, &unit)) return Float((Real)number, unit);
            if (method == 20) return Undef();
            return numberTextError(text, "' is not a number.");
        }
        case 22: {  /* Join(texts) - the prelude passes an array of strings */
            Arr* items;
            uint64_t total = 0;
            uint32_t i;
            Str* r;
            fire_char16* d;
            if (a0.kind != K_Array) return fireError("ArgumentException", "Join expects a List or an array.");
            items = arrOf(a0);
            for (i = 0; i < items->length; i++) total += strOf(arrItems(items)[i])->length + (i > 0 ? len : 0);
            r = allocStrOr(total, list);
            if (FIRE_UNLIKELY(!r)) return strTooLong(total);
            d = strChars(r);
            for (i = 0; i < items->length; i++) {
                const Str* part;
                if (i > 0) { memcpy(d, s, len * sizeof(fire_char16)); d += len; }
                part = strOf(arrItems(items)[i]);
                memcpy(d, part->data, part->length * sizeof(fire_char16));
                d += part->length;
            }
            return StrV(r);
        }
        case 21: {  /* CompareTo(other) */
            Chars v = charsOf(a0);
            uint32_t n = len < v.n ? len : v.n, i;
            for (i = 0; i < n; i++)
                if (s[i] != charsPtr(&v)[i]) return Int(s[i] < charsPtr(&v)[i] ? -1 : 1);
            return Int(len < v.n ? -1 : (len > v.n ? 1 : 0));
        }
        case 23: case 24: {  /* CompareIgnoreCase(other), EqualsIgnoreCase(other): ordinal, every character as its upper case (OrdinalIgnoreCase) */
            Chars v;
            uint32_t n, i;
            if (method == 24 && a0.kind == K_Undefined) return Bool(false);
            v = charsOf(a0);
            n = len < v.n ? len : v.n;
            if (method == 24 && len != v.n) return Bool(false);
            for (i = 0; i < n; i++) {
                uint32_t x = toUpperC(s[i]), y = toUpperC(charsPtr(&v)[i]);
                if (x != y) return method == 24 ? Bool(false) : Int(x < y ? -1 : 1);
            }
            if (method == 24) return Bool(true);
            return Int(len < v.n ? -1 : (len > v.n ? 1 : 0));
        }
        default: fatal("Unknown string method.");
    }
}

/* `__CharCall(id, char)`: the methods of `char`. */
FIRE_FN Value charCall(int64_t method, Value ch, OwnList* list) {
    uint32_t c;
    if (ch.kind != K_Char) fatal("The char method was called on something that is not a char.");
    c = (uint32_t)ch.i;
    switch ((int)method) {
        case 1: return Bool(c >= '0' && c <= '9');
        case 2: return Bool(isLetterC(c));
        case 3: return Bool(isLetterC(c) || (c >= '0' && c <= '9'));
        case 4: return Bool(isWhiteC(c));
        case 5: return Bool(toLowerC(c) != c);
        case 6: return Bool(toUpperC(c) != c || c == 0xDF);
        case 7: return Char(toUpperC(c));
        case 8: return Char(toLowerC(c));
        case 9: { fire_char16 u = (fire_char16)c; return newStrFrom(&u, 1, list); }
        case 10: return Int(c);
        default: fatal("Unknown char method.");
    }
}

/* ---- embedded files: `new Resource("path")` (docs/stdlib/resources.md) ------------------------------------------------------------------------------------------------- */
/* The files the compiler embedded in the program: the generated file points these at its table (a library without resources has none). */
typedef struct ResEntry { const char* name; const uint8_t* data; uint32_t length; } ResEntry;
extern FIRE_RT_DATA const ResEntry* g_resources;
extern FIRE_RT_DATA int g_resourceCount;

/* The UTF-16 units of UTF-8 bytes (invalid sequences become U+FFFD, characters above U+FFFF two surrogates - like the VM): written to `out` (when it is not
 * null); returns their number. */
FIRE_FN uint32_t decodeUtf8(const uint8_t* p, size_t n, fire_char16* out) {
    size_t i = 0;
    uint32_t count = 0;
    while (i < n) {
        uint32_t c = p[i], extra = 0, k;
        bool ok = true;
        if (c < 0x80) { extra = 0; }
        else if (c >= 0xC2 && c < 0xE0) { c &= 0x1F; extra = 1; }
        else if (c >= 0xE0 && c < 0xF0) { c &= 0x0F; extra = 2; }
        else if (c >= 0xF0 && c < 0xF5) { c &= 0x07; extra = 3; }
        else { if (out) out[count] = (fire_char16)0xFFFD; count++; i++; continue; }
        for (k = 1; k <= extra; k++) {
            if (i + k >= n || (p[i + k] & 0xC0) != 0x80) { ok = false; break; }
            c = (c << 6) | (p[i + k] & 0x3F);
        }
        if (!ok) { if (out) out[count] = (fire_char16)0xFFFD; count++; i++; continue; }
        i += extra + 1;
        if (c >= 0x10000) {
            c -= 0x10000;
            if (out) { out[count] = (fire_char16)(0xD800 + (c >> 10)); out[count + 1] = (fire_char16)(0xDC00 + (c & 0x3FF)); }
            count += 2;
        }
        else { if (out) out[count] = (fire_char16)c; count++; }
    }
    return count;
}

FIRE_FN Value newStrFromUtf8(const uint8_t* p, size_t n, OwnList* list) {
    uint32_t count = decodeUtf8(p, n, NULL);
    Str* s = allocStr(count, list);
    decodeUtf8(p, n, strChars(s));
    return StrV(s);
}

/* UTF-16 -> UTF-8 into `out` (cut when it does not fit). */
FIRE_FN void strToUtf8(Value v, char* out, uint32_t cap) {
    uint32_t n = 0, i;
    if (v.kind == K_String) {
        const Str* s = strOf(v);
        for (i = 0; i < s->length && n + 4 < cap; i++) {
            uint32_t c = s->data[i];
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < s->length) { c = 0x10000 + ((c - 0xD800) << 10) + (s->data[i + 1] - 0xDC00); i++; }
            if (c < 0x80) out[n++] = (char)c;
            else if (c < 0x800) { out[n++] = (char)(0xC0 | (c >> 6)); out[n++] = (char)(0x80 | (c & 0x3F)); }
            else if (c < 0x10000) { out[n++] = (char)(0xE0 | (c >> 12)); out[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[n++] = (char)(0x80 | (c & 0x3F)); }
            else { out[n++] = (char)(0xF0 | (c >> 18)); out[n++] = (char)(0x80 | ((c >> 12) & 0x3F)); out[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[n++] = (char)(0x80 | (c & 0x3F)); }
        }
    }
    out[n] = 0;
}
/* ---- `__EnvCall(id[, a[, b]])` (EnvironmentMethods): the process - arguments, path, environment variables, line break, platform. What depends on the
 * system is the platform layer's (fire_plat_eachArg, fire_plat_programPath, fire_plat_getenv/setenv/envEach, fire_plat_name). ---- */
extern FIRE_RT_DATA int g_argc;
extern FIRE_RT_DATA char** g_argv;
/* The entry point of a process hands over its arguments (before fire_init). */
FIRE_FN void fire_setArgs(int argc, char** argv) {
    g_argc = argc; g_argv = argv;
#if defined(FIRE_PLATFORM_POSIX_H) || defined(FIRE_PLATFORM_WIN32_H)
    /* FIRE_STDOUT_LINES=1 (as the VM, native/vm/fire.c): stdout is written line by line also into a pipe - spark's Output panel shows a running program's
     * lines as they come, not at its end. The C runtime of Windows has no line buffering (_IOLBF is full buffering there): stdout is not buffered at all. */
    {
        char lines[4];
        if (fire_plat_getenv("FIRE_STDOUT_LINES", lines, sizeof lines) > 0 && lines[0] == '1') {
#if defined(_WIN32)
            setvbuf(stdout, NULL, _IONBF, 0);
#else
            setvbuf(stdout, NULL, _IOLBF, 0);
#endif
        }
    }
#endif
}

typedef struct FireEnvPair { char* name; char* value; } FireEnvPair;
typedef struct FireEnvList { FireEnvPair* items; uint32_t count, cap; char** args; uint32_t argCount, argCap; } FireEnvList;
FIRE_FN void fire_envAddArg(const char* utf8, void* ctx) {
    FireEnvList* l = (FireEnvList*)ctx;
    size_t n = strlen(utf8);
    char* copy = (char*)fire_malloc(n + 1);
    if (copy == NULL) return;
    memcpy(copy, utf8, n + 1);
    if (l->argCount == l->argCap) {
        uint32_t cap = l->argCap ? l->argCap * 2 : 8;
        char** grown = (char**)fire_realloc(l->args, sizeof(char*) * cap);
        if (grown == NULL) { free(copy); return; }
        l->args = grown;
        l->argCap = cap;
    }
    l->args[l->argCount++] = copy;
}
FIRE_FN void fire_envAddVar(const char* name, size_t nameLen, const char* value, void* ctx) {
    FireEnvList* l = (FireEnvList*)ctx;
    size_t vn = strlen(value);
    FireEnvPair p;
    p.name = (char*)fire_malloc(nameLen + 1);
    p.value = (char*)fire_malloc(vn + 1);
    if (p.name == NULL || p.value == NULL) { free(p.name); free(p.value); return; }
    memcpy(p.name, name, nameLen); p.name[nameLen] = 0;
    memcpy(p.value, value, vn + 1);
    if (l->count == l->cap) {
        uint32_t cap = l->cap ? l->cap * 2 : 32;
        FireEnvPair* grown = (FireEnvPair*)fire_realloc(l->items, sizeof(FireEnvPair) * cap);
        if (grown == NULL) { free(p.name); free(p.value); return; }
        l->items = grown;
        l->cap = cap;
    }
    l->items[l->count++] = p;
}
FIRE_FN int fire_envPairCmp(const void* a, const void* b) { return strcmp(((const FireEnvPair*)a)->name, ((const FireEnvPair*)b)->name); }

/* The name of a variable as UTF-8 (false: not a name - empty, or with '='). */
FIRE_FN bool fire_envName(Value v, char* out, uint32_t cap) {
    out[0] = 0;
    if (v.kind != K_String || strOf(v)->length == 0) return false;
    strToUtf8(v, out, cap);
    return out[0] != 0 && strchr(out, '=') == NULL;
}

FIRE_FN Value fire_exc_trace(Value e, OwnList* list);
FIRE_FN Value fire_exc_frames(Value e, Value index, Value part, OwnList* list);
FIRE_FN void fire_exc_awaited(Value e);
FIRE_FN const char* kindName(Value v);
FIRE_FN Value envCall(int64_t id, Value a, Value b, OwnList* list) {
    char name[1024];
    char text[1200];
    switch ((int)id) {
        case 9: return fire_exc_trace(a, list);   /* e.StackTrace (docs/spec/STACKTRACE.md) */
        case 11:   /* `await [ ... ]` (__Await.All): the exception of a task thrown again here gets the section of the waiting one (`--- awaited at ---`) */
            fire_exc_awaited(a);
            return Undef();
        case 15:   /* the typed copy of the prelude (__CopyTo, docs/spec/TYPING.md 4.9): the type of `a` for a message - its class, or its kind as the run time names it */
            if (a.kind == K_Class && leafAlive(a)) { const char* cn = className(asObj(a)->cls); return newStrFromUtf8((const uint8_t*)cn, strlen(cn), list); }
            {
                const char* kn = a.kind == K_Int ? "int" : a.kind == K_Float ? "float" : a.kind == K_Bool ? "bool" : a.kind == K_Char ? "char" : a.kind == K_String ? "string"
                    : a.kind == K_Word ? "word" : a.kind == K_Array ? "array" : a.kind == K_Buffer ? "buffer" : a.kind == K_Lambda ? "lambda" : kindName(a);
                return newStrFromUtf8((const uint8_t*)kn, strlen(kn), list);
            }
        case 16:   /* the prelude (and http.rpc): is `a` an object - `is of class` is true for an array and a buffer too (DECISIONS Nachtrag 21.12.2026), where
                    * only an object is meant (ownership by a container, a handle's address, ...) this asks; a destroyed object is one as well */
            return Bool(a.kind == K_Class);
        case 12:   /* the prelude's containers: is `a` usable - not a destroyed object (SPEC 2.3: `is of` a class would throw) */
            return Bool(a.kind != K_Class || leafAlive(a));
        case 13:   /* Handler.Alive(f) (the prelude): can a handler a class keeps be called - false for undefined and a lambda whose `on` target is
                    * destroyed, which is skipped like the callbacks the runtime calls itself (lamTargetGone, SPEC 4.2) */
            return Bool(a.kind != K_Undefined && !lamTargetGone(a));
        case 14: {   /* the prelude's List.GetEnumerator: is the class of `a` exactly the one named `b` ("List" - not a subclass, which may override `operator[]`) */
            const char* cn;
            const Str* sn;
            uint32_t i;
            if (a.kind != K_Class || !leafAlive(a) || b.kind != K_String) return Bool(false);
            cn = className(asObj(a)->cls);
            sn = strOf(b);
            if (strlen(cn) != sn->length) return Bool(false);
            for (i = 0; i < sn->length; i++) if ((fire_char16)(unsigned char)cn[i] != sn->data[i]) return Bool(false);
            return Bool(true);
        }
        case 10:   /* e.Frames: b -1 the number of frames, else frame b / 4, part b % 4 */
            if (b.kind != K_Int || b.i < 0) return fire_exc_frames(a, Int(-1), Int(0), list);
            return fire_exc_frames(a, Int(b.i / 4), Int(b.i % 4), list);
        case 1: {   /* Args */
            FireEnvList l;
            Arr* arr;
            uint32_t i;
            memset(&l, 0, sizeof l);
            fire_plat_eachArg(g_argc, g_argv, fire_envAddArg, &l);
            arr = allocArr(l.argCount, list);
            for (i = 0; i < l.argCount; i++) {
                arrItems(arr)[i] = newStrFromUtf8((const uint8_t*)l.args[i], strlen(l.args[i]), list);
                retain(arrItems(arr)[i]);
                free(l.args[i]);
            }
            free(l.args);
            return ArrV(arr);
        }
        case 2: {   /* ProgramPath: what the system tells, else argv[0] */
            char path[4096];
            int n = fire_plat_programPath(path, sizeof path);
            if (n <= 0 && g_argc > 0 && g_argv != NULL && g_argv[0] != NULL) { strncpy(path, g_argv[0], sizeof path - 1); path[sizeof path - 1] = 0; n = (int)strlen(path); }
            return newStrFromUtf8((const uint8_t*)path, n > 0 ? (size_t)n : 0, list);
        }
        case 3: {   /* Get */
            int n;
            char* value;
            Value r;
            if (!fire_envName(a, name, sizeof name)) { snprintf(text, sizeof text, "Environment.Get: '%s' is not a name of an environment variable.", name); return fireError("ArgumentException", text); }
            value = (char*)fire_malloc(FIRE_ENV_VALUE_MAX);
            if (value == NULL) return Undef();
            n = fire_plat_getenv(name, value, FIRE_ENV_VALUE_MAX);
            r = n < 0 ? Undef() : newStrFromUtf8((const uint8_t*)value, (size_t)n, list);
            free(value);
            return r;
        }
        case 4: {   /* Set (undefined removes) */
            if (!fire_envName(a, name, sizeof name)) { snprintf(text, sizeof text, "Environment.Set: '%s' is not a name of an environment variable.", name); return fireError("ArgumentException", text); }
            if (b.kind == K_Undefined) { fire_plat_setenv(name, NULL); return Undef(); }
            if (b.kind != K_String) return fireError("ArgumentException", "Environment.Set: the value must be a string (or undefined to remove the variable).");
            {
                uint32_t cap = strOf(b)->length * 4 + 4;
                char* value = (char*)fire_malloc(cap);
                if (value == NULL) return Undef();
                strToUtf8(b, value, cap);
                fire_plat_setenv(name, value);
                free(value);
            }
            return Undef();
        }
        case 5: {   /* Variables: name, value, name, value, ... sorted by name */
            FireEnvList l;
            Arr* arr;
            uint32_t i;
            memset(&l, 0, sizeof l);
            fire_plat_envEach(fire_envAddVar, &l);
            if (l.count > 1) qsort(l.items, l.count, sizeof(FireEnvPair), fire_envPairCmp);
            arr = allocArr(l.count * 2, list);
            for (i = 0; i < l.count; i++) {
                arrItems(arr)[2 * i] = newStrFromUtf8((const uint8_t*)l.items[i].name, strlen(l.items[i].name), list);
                arrItems(arr)[2 * i + 1] = newStrFromUtf8((const uint8_t*)l.items[i].value, strlen(l.items[i].value), list);
                retain(arrItems(arr)[2 * i]);
                retain(arrItems(arr)[2 * i + 1]);
                free(l.items[i].name);
                free(l.items[i].value);
            }
            free(l.items);
            return ArrV(arr);
        }
#if defined(_WIN32)
        case 6: return newStrFromUtf8((const uint8_t*)"\r\n", 2, list);
#else
        case 6: return newStrFromUtf8((const uint8_t*)"\n", 1, list);
#endif
        case 7: return newStrFromUtf8((const uint8_t*)fire_plat_name(), strlen(fire_plat_name()), list);
        case 8: {   /* Memory: 1 total, 2 free, 3 this program's (bytes; undefined where the system does not tell) */
            int64_t m = a.kind == K_Int ? fire_plat_memory((int)a.i) : -1;
            return m < 0 ? Undef() : Int(m);
        }
    }
    fatal("Unknown Environment function.");
    return Undef();
}

/* `__ResourceCall(op, id)`: 0 count, 1 length, 2 bytes (a buffer), 3 name, 4 text (UTF-8). */
FIRE_FN Value resourceCall(int64_t op, Value id, OwnList* list) {
    const ResEntry* r;
    if (op == 0) return Int(g_resourceCount);
    if (id.kind != K_Int) fatal("A Resource needs a path that is a string literal: new Resource(\"images/logo.png\") - the compiler embeds the file.");
    if (id.i < 0 || id.i >= g_resourceCount) fatal("No resource with that number.");
    r = &g_resources[id.i];
    switch ((int)op) {
        case 1: return Int((int64_t)r->length);
        case 2: { Buf* b = allocBuf(r->length, list); if (r->length) dataCopy(b->data, r->data, r->length); return BufV(b); }
        case 3: return newStrFromUtf8((const uint8_t*)r->name, strlen(r->name), list);
        case 4: return newStrFromUtf8(r->data, r->length, list);
        default: fatal("Unknown resource operation.");
    }
}

/* ---- Number formats of `$"{x:F2}"` (Value.Format): X/x, D, B, F, E ------------------------------------------------------ */
/* (a value of the wrong kind for the letter: the VM's catchable ArgumentException, Value.RequireFormatKind) */
FIRE_COLD FIRE_FN Value formatKindError(Value specV, const char* allowed, uint8_t kind) {
    char name[64], text[220];
    strToUtf8(specV, name, sizeof name);
    snprintf(text, sizeof text, "Format specifier '%s' expects %s, not %s.", name, allowed, coerceKindName(kind));
    return fireError("ArgumentException", text);
}
/* (a format specifier that is not one, `{x:Q9}`, `{x:X4Z}`: the ArgumentException naming the part that is wrong - `count` characters from `at`) */
FIRE_COLD FIRE_FN Value formatSpecError(Value specV, uint32_t at, uint32_t count, const char* why) {
    char name[64], part[64], text[400];
    Str piece = *strOf(specV);   /* (a view of the part: only read here) */
    strToUtf8(specV, name, sizeof name);
    piece.data += at;
    piece.length = count;
    strToUtf8(StrV(&piece), part, sizeof part);
    snprintf(text, sizeof text, "Invalid format specifier '%s': '%s' %s (known: X/x, B, D, F, E, each with an optional width or number of decimals "
        "from 0 to 99, like 'F2', 'X4', 'D5').", name, part, why);
    return fireError("ArgumentException", text);
}
FIRE_FN Value formatValue(Value v, Value specV, OwnList* list) {
    const Str* spec = strOf(specV);
    char text[400];
    int n = 0;
    uint32_t first, letter;
    int64_t number = -1;       /* the digits after the letter */
    bool hasNumber = false;
    if (spec->length == 0) return toStringValue(v, list);
    first = spec->data[0];
    letter = toUpperC(first);
    if (letter != 'X' && letter != 'D' && letter != 'B' && letter != 'F' && letter != 'E') return formatSpecError(specV, 0, 1, "is not a format letter");
    {
        /* (after the letter only digits: the width or the decimals, 0 to 99 - anything else names the part that is wrong) */
        int64_t acc = 0;
        uint32_t i;
        for (i = 1; i < spec->length; i++) {
            uint32_t d = spec->data[i];
            if (d < '0' || d > '9') return formatSpecError(specV, i, spec->length - i, "is not a width or a number of decimals (only digits may follow the letter)");
            acc = acc * 10 + (d - '0');
            if (acc > 99) return formatSpecError(specV, 1, spec->length - 1, "is more than 99 (the width or the number of decimals)");
        }
        if (spec->length > 1) { hasNumber = true; number = acc; }
    }
    if (letter == 'X' || letter == 'D' || letter == 'B') {
        uint64_t u;
        char digits[80];
        int dn = 0, width, i;
        bool negative = false;
        fire_char16 wide[400];
        uint32_t wn;
        if (v.kind != K_Int && v.kind != K_Word) return formatKindError(specV, "Int/Word", v.kind);
        u = v.kind == K_Word ? (uint64_t)v.w : (uint64_t)v.i;
        if (letter == 'X') {
            const char* hex = first == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            do { digits[dn++] = hex[u & 15]; u >>= 4; } while (u);
        } else if (letter == 'B') {
            do { digits[dn++] = (char)('0' + (u & 1)); u >>= 1; } while (u);
        } else {
            negative = v.kind == K_Int && v.i < 0;
            if (negative) u = 0 - u;
            do { digits[dn++] = (char)('0' + u % 10); u /= 10; } while (u);
        }
        width = hasNumber ? (int)number : 0;
        if (negative) text[n++] = '-';
        for (i = dn; i < width && n < 380; i++) text[n++] = '0';
        while (dn) text[n++] = digits[--dn];
        wn = widenAscii(text, (uint32_t)n, wide);
        return newStrFrom(wide, wn, list);
    }
    if (letter == 'F') {
        double d;
        int prec;
        fire_char16 wide[400];
        uint32_t wn;
        if (v.kind != K_Int && v.kind != K_Float && v.kind != K_Word) return formatKindError(specV, "Int/Float/Word", v.kind);
        d = v.kind == K_Word ? (double)wordReal(v) : (double)toR(v);
        prec = hasNumber ? (int)number : 2;
        if (isnan(d)) n = snprintf(text, sizeof text, "NaN");
        else if (isinf(d)) n = snprintf(text, sizeof text, "%s", d < 0 ? "-Infinity" : "Infinity");
        else n = snprintf(text, sizeof text, "%.*f", prec, FIRE_CC_FIXED(d, prec));
        if (n < 0 || n >= (int)sizeof text) return fireError("ArgumentException", "The formatted number is too long.");
        wn = widenAscii(text, (uint32_t)n, wide);
        return newStrFrom(wide, wn, list);
    }
    if (letter == 'E') {
        /* scientific: `1.234560E+004` (six decimals by default, an exponent of at least three digits, `e` in lower case for `e`) */
        double d;
        int prec;
        fire_char16 wide[400];
        uint32_t wn;
        if (v.kind != K_Int && v.kind != K_Float && v.kind != K_Word) return formatKindError(specV, "Int/Float/Word", v.kind);
        d = v.kind == K_Word ? (double)wordReal(v) : (double)toR(v);
        prec = hasNumber ? (int)number : 6;
        if (isnan(d)) n = snprintf(text, sizeof text, "NaN");
        else if (isinf(d)) n = snprintf(text, sizeof text, "%s", d < 0 ? "-Infinity" : "Infinity");
        else {
            char raw[400];
            char* e = raw;
            int digits, i;
            int rn = snprintf(raw, sizeof raw, first == 'E' ? "%.*E" : "%.*e", prec, d);
            if (rn < 0 || rn >= (int)sizeof raw - 4) return fireError("ArgumentException", "The formatted number is too long.");
            while (*e && *e != 'E' && *e != 'e') e++;
            n = (int)(e - raw);
            memcpy(text, raw, (size_t)n);
            text[n++] = *e;
            text[n++] = e[1];                      /* the sign */
            digits = (int)strlen(e + 2);
            for (i = digits; i < 3; i++) text[n++] = '0';
            memcpy(text + n, e + 2, (size_t)digits);
            n += digits;
        }
        wn = widenAscii(text, (uint32_t)n, wide);
        return newStrFrom(wide, wn, list);
    }
    return formatSpecError(specV, 0, 1, "is not a format letter");
}

#ifdef FIRE_REFLECTION
/* ---------------------------------------------------------------------------------------------------------------------
 * Reflection (SPEC 8.13): the tables describe the classes of the program (written by the generator); the functions that read, write and call members by name
 * are generated, they use the field helpers and dispatchers of the program.
 * --------------------------------------------------------------------------------------------------------------------- */
typedef struct RfMember {
    const char* name; const char* kind; const char* type; const char* access;
    uint8_t flags;                    /* 1 static, 2 readonly, 4 can read, 8 can write */
    const char* unit; const char* declared;
    const char* const* pnames; const char* const* ptypes; uint32_t pcount;
    Value (*attrs)(OwnList* list);    /* the attributes as [[name, values, texts], ...] (generated), null: none */
} RfMember;
typedef struct RfClass {
    const char* name; const char* base; uint8_t isActor;
    const char* const* ifaces; uint32_t nIfaces;            /* every interface the class reaches (also over its base classes): Type.Interfaces */
    const char* const* declIfaces; uint32_t nDeclIfaces;    /* the ones it names itself: Type.DeclaredInterfaces */
    const RfMember* members; uint32_t nMembers;
    Value (*attrs)(OwnList* list);    /* the attributes before the class (generated), null: none */
    const char* const* stripped; uint32_t nStripped;   /* the methods stripping left out, after the highest level that keeps them ("1Bark"; docs/spec/NATIVE_BACKEND.md) */
    Value (*make)(int argc, const Value* items, OwnList* list, uint32_t caller);   /* a class of a plugin: Reflect.New (NULL: the program knows the class) */
} RfClass;

/* The string against a UTF-8 text, both as UTF-16 units (the text as utf8ToUtf16 reads it, but the whole of it - a name has no limit): <0, 0, >0 as the order of
 * the units, then of the lengths (the order the sorted tables of the reflection are in, gen/reflection.c). */
FIRE_FN int strCmpUtf8(const Str* s, const char* utf8) {
    const unsigned char* p = (const unsigned char*)utf8;
    uint32_t i = 0, len = s->length;
    fire_char16 low = 0;
    bool pending = false;
    for (;;) {
        fire_char16 u;
        if (pending) { u = low; pending = false; }
        else {
            unsigned c = *p;
            uint32_t cp;
            if (!c) break;
            p++;
            if (c < 0x80) cp = c;
            else if ((c >> 5) == 6 && *p) cp = ((c & 0x1F) << 6) | (*p++ & 0x3F);
            else if ((c >> 4) == 14 && p[0] && p[1]) { cp = ((c & 0x0F) << 12) | ((p[0] & 0x3Fu) << 6) | (p[1] & 0x3Fu); p += 2; }
            else if ((c >> 3) == 30 && p[0] && p[1] && p[2]) { cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(p[0] & 0x3F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3Fu); p += 3; }
            else cp = 0xFFFD;
            if (cp >= 0x10000) { cp -= 0x10000; u = (fire_char16)(0xD800 + (cp >> 10)); low = (fire_char16)(0xDC00 + (cp & 0x3FF)); pending = true; }
            else u = (fire_char16)cp;
        }
        if (i >= len) return -1;
        if (s->data[i] != u) return s->data[i] < u ? -1 : 1;
        i++;
    }
    return i < len ? 1 : 0;
}
/* Is the string equal to this UTF-8 text (all of it: two names that differ only after the 158th unit are two names)? */
FIRE_FN bool strIs(Value v, const char* utf8) {
    return v.kind == K_String && strCmpUtf8(strOf(v), utf8) == 0;
}
/* A string value made from UTF-8 text (owned by the temporary pool of `list`). */
FIRE_FN Value strFromUtf8(const char* utf8, OwnList* list) {
    fire_char16 buf[400];
    uint32_t n = utf8ToUtf16(utf8, buf, 400);
    return newStrFrom(buf, n, list);
}
/* An array of strings. */
FIRE_FN Value strArrayOf(const char* const* items, uint32_t n, OwnList* list) {
    Arr* a = allocArr(n, list);
    uint32_t i;
    for (i = 0; i < n; i++) { arrItems(a)[i] = strFromUtf8(items[i], list); retain(arrItems(a)[i]); }
    return ArrV(a);
}
/* Generated: builds a ReflectionException (message) owned by the global scope. */
FIRE_HOST_EXTERN Value makeReflectError(Value message);
#endif

FIRE_FN const char* kindName(Value v) {
    switch (v.kind) {
        case K_Bool: return "Bool"; case K_Int: return "Int"; case K_Float: return "Float"; case K_Char: return "Char"; case K_String: return "String";
        case K_Class: return "Class"; case K_Lambda: return "Lambda"; case K_PtrVar: case K_PtrByte: case K_PtrElem: case K_PtrField: return "Pointer"; case K_Array: return "Array"; case K_Buffer: return "Buffer";
        case K_Word: return "Word";
        default: return "Undefined";
    }
}
/* Unit.Sqrt: the square root of a unit (`m^2` -> `m`, `cm^2` -> `cm`); false when an exponent is odd. A display symbol that ends in `^2` (and has no other
 * operator) loses it, otherwise the root has none. */
FIRE_FN bool unitSqrt(uint32_t u, uint32_t* out) {
    const UnitDef* x;
    int32_t dims[FIRE_NDIMS];
    char* display = NULL;
    uint32_t id;
    int i;
    if (unitIsUnitless(u)) { *out = u; return true; }
    x = &g_ud[u];
    for (i = 0; i < FIRE_NDIMS; i++) { if (x->dims[i] % 2 != 0) return false; dims[i] = x->dims[i] / 2; }
    if (x->display && unitLinear(u)) {
        size_t l = strlen(x->display), k;
        bool simple = l > 2 && strcmp(x->display + l - 2, "^2") == 0;
        for (k = 0; simple && k + 2 < l; k++) if (x->display[k] == '/' || x->display[k] == '*' || x->display[k] == '^') simple = false;
        if (simple) {
            display = (char*)fire_malloc(l - 1);
            if (!display) outOfMemory();
            memcpy(display, x->display, l - 2);
            display[l - 2] = 0;
        }
    }
    id = unitIntern(dims, sqrt(x->scale), display);
    if (display && g_ud[id].display != display) free(display);   /* an equal unit existed */
    *out = id;
    return true;
}
/* `__MathCall(id, x[, y])` (fire.Standard.MathMethods): Sqrt (also of the unit), Round/Floor/Ceiling (the unit stays, an int stays), the angle and exponential
 * functions of a number without unit, Atan2 of two values of one dimension. */
/* The hash of a key of Dictionary/HashSet (MathCall 15, MathMethods.KeyHash): numbers by their value in the base unit (an integral one like an int),
 * strings by their text, chars and bools by their value, everything else by identity. The tables keep the order of insertion: a different value than the
 * VM's changes nothing a program sees. */
FIRE_FN uint64_t fire_mixHash(uint64_t h) { h ^= h >> 33; h *= 0xff51afd7ed558ccdULL; h ^= h >> 33; return h; }
FIRE_FN int64_t keyHash(Value x) {
    switch (x.kind) {
        case K_Int: case K_Float: {
            double v, b;
            if (x.kind == K_Int && unitIsUnitless(x.unit)) return (int64_t)fire_mixHash((uint64_t)x.i);
            v = x.kind == K_Int ? (double)x.i : (double)x.f;
            b = v;
            if (!unitIsUnitless(x.unit) && !unitToBase(v, x.unit, &b)) b = v;
            if (b == floor(b) && fabs(b) < 9e15) return (int64_t)fire_mixHash((uint64_t)(int64_t)b);
            { uint64_t bits; memcpy(&bits, &b, sizeof bits); return (int64_t)fire_mixHash(bits); }
        }
        case K_String: {
            const Str* s = strOf(x);
            uint64_t h = 1469598103934665603ULL;
            uint32_t k;
            for (k = 0; k < s->length; k++) { h ^= (uint64_t)s->data[k]; h *= 1099511628211ULL; }
            return (int64_t)h;
        }
        case K_Undefined: return 0;
        case K_Word: return (int64_t)fire_mixHash((uint64_t)x.w);   /* (like an int with the same bits: `==` takes them as equal) */
        case K_Char: case K_Bool: return (int64_t)fire_mixHash((uint64_t)x.i ^ ((uint64_t)x.kind << 56));
        case K_Class: if (recordDesc(x)) return recordDesc(x)->recHash(x);   /* (a record: by its content) */
            /* fall through */
        case K_Array: case K_Buffer: return (int64_t)fire_mixHash((uint64_t)leafKey(x));
        case K_PtrByte: case K_PtrElem: case K_PtrField: return (int64_t)fire_mixHash((uint64_t)(uintptr_t)ptrAddr(x));
        case K_Lambda:
            if (x.p && ((const Lam*)x.p)->origin) {   /* (a method reference: by its method and target, as `==` compares it) */
                const char* o = ((const Lam*)x.p)->origin;
                Value on = ((const Lam*)x.p)->on;
                uint64_t h = 1469598103934665603ULL;
                for (; *o; o++) { h ^= (uint64_t)(unsigned char)*o; h *= 1099511628211ULL; }
                return (int64_t)fire_mixHash(h ^ (on.kind == K_Class ? (uint64_t)leafKey(on) : 0));
            }
            return (int64_t)fire_mixHash((uint64_t)(uintptr_t)x.p);
        default: return (int64_t)fire_mixHash((uint64_t)(uintptr_t)x.p);
    }
}

FIRE_FN Value mathCall(int64_t method, Value x, Value y) {
    static const char* const names[] = {"", "Sqrt", "Round", "Floor", "Ceiling", "Sin", "Cos", "Tan", "Asin", "Acos", "Atan", "Atan2", "Log", "Log10", "Exp"};
    const char* name = method >= 1 && method <= 14 ? names[method] : "?";
    char text[200];
    double v;
    if (method == 15) return Int(keyHash(x));
    if (method == 16) {
        /* `x$int`, `x$byte`, ... (docs/spec/TYPING.md 4.2.1): a float becomes a whole number before it is cut to the target - the fraction dropped, then its
         * low 64 bits (two's complement; NaN and infinity: 0); every other value as it is (the conversion after it treats it like `!` does) */
        double t;
        uint64_t u;
        if (x.kind != K_Float) return x;
        t = trunc((double)x.f);
        if (t != t || isinf(t)) return Int(0, x.unit);
        u = t < 0 ? (uint64_t)0 - (uint64_t)fmod(-t, 18446744073709551616.0) : (uint64_t)fmod(t, 18446744073709551616.0);
        return Int((int64_t)u, x.unit);
    }
    if (x.kind != K_Int && x.kind != K_Float) {
        snprintf(text, sizeof text, "Math.%s expects a number, not a value of type '%s'.", name, kindName(x));
        return fireError("ArgumentException", text);
    }
    v = toR(x);
    switch ((int)method) {
        case 1: {
            uint32_t root;
            if (!unitSqrt(x.unit, &root)) {
                snprintf(text, sizeof text, "Math.Sqrt: the unit '%s' has no square root.", g_ud[x.unit].name);
                return fireError("ArgumentException", text);
            }
            return Float((Real)sqrt(v), root);
        }
        case 2: case 3: case 4:
            if (x.kind == K_Int) return x;
            return Float((Real)(method == 2 ? round(v) : method == 3 ? floor(v) : ceil(v)), x.unit);
        case 11: {
            double yv;
            if (y.kind != K_Int && y.kind != K_Float) {
                snprintf(text, sizeof text, "Math.Atan2 expects two numbers, not a value of type '%s'.", kindName(y));
                return fireError("ArgumentException", text);
            }
            if (!unitCompatible(x.unit, y.unit)) {
                snprintf(text, sizeof text, "Math.Atan2 expects two values of the same dimension, not '%s' and '%s'.", g_ud[x.unit].name, g_ud[y.unit].name);
                return fireError("ArgumentException", text);
            }
            if (!unitConvert(v, x.unit, y.unit, &yv)) return Undef();
            return Float((Real)atan2(yv, (double)toR(y)));
        }
    }
    if (!unitIsUnitless(x.unit)) {
        snprintf(text, sizeof text, "Math.%s expects a number without unit, not one in '%s'.", name, g_ud[x.unit].name);
        return fireError("ArgumentException", text);
    }
    switch ((int)method) {
        case 5: return Float((Real)sin(v));
        case 6: return Float((Real)cos(v));
        case 7: return Float((Real)tan(v));
        case 8: return Float((Real)asin(v));
        case 9: return Float((Real)acos(v));
        case 10: return Float((Real)atan(v));
        case 12: return Float((Real)log(v));
        case 13: return Float((Real)log10(v));
        case 14: return Float((Real)exp(v));
    }
    fatal("Unknown Math function.");
}

/* `__BitsCall(id, x[, y[, z]])` (fire.Standard.BitsMethods): the bits of an int or a word - counted, rotated, reversed - and the IEEE bits of a float. An
 * int in the width of the program's int (or the low `width` bits), a word in FIRE_WORD_BITS; a result in that width is an int of the program, one of a smaller
 * width the unsigned number of its bits; a number that does not fit the program's int keeps its 64 bits (IntNative), as in the VM. */
static const char* const g_bitsNames[] = {"", "PopCount", "LeadingZeros", "TrailingZeros", "RotateLeft", "RotateRight", "ReverseBytes", "ReverseBits",
    "FromFloat64", "ToFloat64", "FromFloat32", "ToFloat32", "FromFloat16", "ToFloat16"};
FIRE_FN Value fire_bitsNumber(Value x, const char* name, double* out) {
    char text[200];
    if (x.kind != K_Int && x.kind != K_Float) {
        snprintf(text, sizeof text, "Bits.%s expects a number, not a value of type '%s'.", name, kindName(x));
        return fireError("ArgumentException", text);
    }
    if (x.unit != 0) {
        snprintf(text, sizeof text, "Bits.%s expects a number without a unit, not one in '%s'.", name, g_ud[x.unit].name);
        return fireError("ArgumentException", text);
    }
    *out = x.kind == K_Int ? (double)x.i : (double)x.f;
    return Int(0);
}
FIRE_FN bool fire_bitsRaw(Value x, const char* name, uint64_t* out, Value* error) {
    char text[200];
    if (x.kind == K_Int) { *out = (uint64_t)x.i; return true; }
    if (x.kind == K_Word) { *out = (uint64_t)x.w; return true; }
    snprintf(text, sizeof text, "Bits.%s expects an int or a word, not a value of type '%s'.", name, kindName(x));
    *error = fireError("ArgumentException", text);
    return false;
}
FIRE_FN Value bitsCall(int64_t method, Value x, Value y, Value z) {
    const char* name = method >= 1 && method <= 13 ? g_bitsNames[method] : "?";
    char text[200];
    double d;
    uint64_t raw, bits, mask, r;
    int w, dflt, i, s;
    bool word, rotate;
    Value width, err;
    switch ((int)method) {
        case 8:  err = fire_bitsNumber(x, name, &d); if (err.kind == K_Undefined) return err; return IntNative((int64_t)fire_doubleBits(d));
        case 9:  if (!fire_bitsRaw(x, name, &raw, &err)) return err; return Float((Real)fire_bitsDouble(raw));
        case 10: err = fire_bitsNumber(x, name, &d); if (err.kind == K_Undefined) return err; return IntNative((int64_t)fire_floatBits(d));
        case 11: if (!fire_bitsRaw(x, name, &raw, &err)) return err; return Float((Real)fire_bitsFloat((uint32_t)raw));
        case 12: err = fire_bitsNumber(x, name, &d); if (err.kind == K_Undefined) return err; return IntNative((int64_t)halfBits(d));
        case 13: if (!fire_bitsRaw(x, name, &raw, &err)) return err; return Float((Real)halfValue((uint16_t)raw));
        default: break;
    }
    if (method < 1 || method > 7) return fireError("ArgumentException", "__BitsCall: unknown function.");
    rotate = method == 4 || method == 5;
    width = rotate ? z : y;
    word = x.kind == K_Word;
    if (!word && x.kind != K_Int) {
        snprintf(text, sizeof text, "Bits.%s expects an int or a word, not a value of type '%s'.", name, kindName(x));
        return fireError("ArgumentException", text);
    }
    dflt = word ? FIRE_WORD_BITS : fire_intBitsOf(x);
    if (width.kind != K_Int && width.kind != K_Undefined) {
        snprintf(text, sizeof text, "Bits.%s expects an int width, not a value of type '%s'.", name, kindName(width));
        return fireError("ArgumentException", text);
    }
    w = width.kind == K_Undefined || width.i == 0 ? dflt : width.i < 1 || width.i > 64 ? -1 : (int)width.i;
    if (w < 0) {
        snprintf(text, sizeof text, "Bits.%s: the width must be 1 to 64, not %lld.", name, (long long)width.i);
        return fireError("ArgumentException", text);
    }
    mask = w >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << w) - 1;
    bits = (word ? (uint64_t)x.w : (uint64_t)x.i) & mask;
    switch ((int)method) {
        case 1: { int n = 0; for (r = bits; r; r &= r - 1) n++; return Int(n); }
        case 2: { int n = 0; if (bits == 0) return Int(w); for (i = w - 1; i >= 0 && !((bits >> i) & 1); i--) n++; return Int(n); }
        case 3: { int n = 0; if (bits == 0) return Int(w); while (!((bits >> n) & 1)) n++; return Int(n); }
        case 4: case 5:
            if (y.kind != K_Int) {
                snprintf(text, sizeof text, "Bits.%s expects an int count, not a value of type '%s'.", name, kindName(y));
                return fireError("ArgumentException", text);
            }
            s = (int)(((y.i % w) + w) % w);
            if (method == 5) s = (w - s) % w;
            r = s == 0 ? bits : ((bits << s) | (bits >> (w - s))) & mask;
            break;
        case 6:
            if (w % 8 != 0) {
                snprintf(text, sizeof text, "Bits.ReverseBytes: the width must be a multiple of 8, not %d.", w);
                return fireError("ArgumentException", text);
            }
            r = 0;
            for (i = 0; i < w / 8; i++) r = (r << 8) | ((bits >> (8 * i)) & 0xFF);
            break;
        default:
            r = 0;
            for (i = 0; i < w; i++) r = (r << 1) | ((bits >> i) & 1);
            break;
    }
    if (word) return WordV(r);
    if (w == dflt && w < 64 && ((r >> (w - 1)) & 1)) return IntNative((int64_t)(r | ~mask));
    return IntNative((int64_t)r);
}
/* `x!Dog` that does not hold (OpCode.CastTo): the ArgumentException of the VM's text. */
FIRE_FN void castFailed(Value v, const char* typeName) {
    char text[200];
    snprintf(text, sizeof text, "Cannot convert a value of type '%s' to '%s'.", v.kind == K_Class ? className(asObj(v)->cls) : kindName(v), typeName);
    fireError("ArgumentException", text);
}

/* `x!List<int>` of an object of the class with other type arguments (DECISIONS Nachtrag 19.12.2026 (3)): "Cannot convert a value of type 'List<any>' to
 * 'List<int>'." - `has` the object as that class with its type arguments (targObjDisplay; vmObjViewDisplay of the VM). */
FIRE_FN void castViewFailed(const char* has, const char* want) {
    char text[700];
    snprintf(text, sizeof text, "Cannot convert a value of type '%s' to '%s'.", has, want);
    fireError("ArgumentException", text);
}

/* `x!Color` (OpCode.ToEnum): a whole number or a value of the same enum becomes a value of the enum `index`; `undefined` stays; anything else is an
 * ArgumentException (the text of the VM). */
FIRE_FN Value toEnum(Value v, uint16_t index) {
    if (v.kind == K_Int && (v.reserved == 0 || v.reserved == index)) return EnumV(v.i, index);
    if (v.kind != K_Undefined) {
        char text[200];
        const FireEnum* own = enumOf(v);
        snprintf(text, sizeof text, "Cannot convert a value of type '%s' to '%s'.", own ? own->name : kindName(v), index <= g_enumCount ? g_enums[index - 1].name : "?");
        fireError("ArgumentException", text);
    }
    return v;
}
/* `value.HasFlag(flag)`: all bits of `flag` are set in `value` (a flag of 0 is always set). */
FIRE_FN Value enumHasFlag(Value v, Value flag) { return Bool(v.kind == K_Int && flag.kind == K_Int && (v.i & flag.i) == flag.i); }

/* What comes before the name of a type in a message: "of type" for a name of the program ("is of type One" - "a"/"an" cannot be told from the first
 * letter of a name: a One, a User, an Item; DECISIONS Nachtrag 14.12.2026 (4)), "a"/"an" for a word of the language (lower case: a string, a lambda
 * with 2 parameter(s), an int). */
FIRE_FN const char* fire_typeArticle(const char* name) {
    if (!(name[0] >= 'a' && name[0] <= 'z')) return "of type";
    return strchr("aeiou", name[0]) ? "an" : "a";
}
/* A parameter or field declared with a class was given something else (DeclaredType.Mismatch of the VM): an ArgumentException. */
FIRE_COLD FIRE_FN void guardClassFailed(Value v, const char* cls, const char* what) {
    char text[300];
    const char* is = fire_typeArticle(cls);
    if (v.kind == K_Undefined)   /* (`defined Dog d`: never undefined) */
        snprintf(text, sizeof text, "%s is %s %s and never undefined.", what, is, cls);
    else
        snprintf(text, sizeof text, "%s is %s %s, not %s.", what, is, cls, v.kind == K_Class ? className(asObj(v)->cls) : enumOf(v) ? enumOf(v)->name : kindName(v));
    fireError("ArgumentException", text);
}

/* "IEnumerable", "IEnumerable`1", "IReadOnlyList" (a head, a name of a declaration): an interface an array, a buffer and a string are of - of their element
 * type (TYPING 4.8; `IReadOnlyList<out T>` with `Count` and `[i]` since DECISIONS Nachtrag 21.12.2026) */
FIRE_FN bool fireIsEnumViewName(const char* n) {
    if (!strncmp(n, "IEnumerable", 11)) return !n[11] || n[11] == '`' || n[11] == '<';
    return !strncmp(n, "IReadOnlyList", 13) && (!n[13] || n[13] == '`' || n[13] == '<');
}
/* A type argument that takes every one (`any`): a declaration `List<any>` checks nothing (the raw form `List` is the same). */
/* `any` written as a type argument of a declaration (`List<any> l`): a declared type argument that is NULL is one not known there (a type parameter without
 * a type argument) and is not checked; this one is - only an object whose type argument is `any` fits (DECISIONS Nachtrag 22.12.2026 (4)). */
FIRE_MAYBE_UNUSED static const TArg g_targAny = { "any", NULL, false, 0, NULL, 0, 0, NULL, NULL, NULL, NULL, 0, NULL, NULL, NULL };
#define FIRE_TARG_ANY (&g_targAny)
FIRE_FN int targIsAny(const TArg* t) { return !t || !t->display[0] || strcmp(t->display, "any") == 0; }
/* `Bag<int> b` given a Bag<string> (DECISIONS D10): "... is a Bag<int>, not Bag<string>." - `want` the type arguments of the declaration, `has` those of
 * the object (null: the raw form, written `any`; the text of the VM, vmTypeArgsFailed). An object of the raw form (`new List()` for a `List<int>`, DECISIONS
 * Nachtrag 19.12.2026) gets what to write instead. */
FIRE_COLD FIRE_FN void guardTypeArgsFailed(const char* cls, const TArg* const* want, const TArg* const* has, int n, const char* what) {
    char text[1600], w[300], h[300];   /* (w and h twice each - gcc -Wformat-truncation) */
    int i, rawForm = 1;
    size_t wn = 0, hn = 0;
    w[0] = h[0] = 0;
    for (i = 0; i < n; i++) {
        wn += (size_t)snprintf(w + wn, wn < sizeof w ? sizeof w - wn : 0, "%s%s", i ? ", " : "", want[i] ? want[i]->display : "any");
        hn += (size_t)snprintf(h + hn, hn < sizeof h ? sizeof h - hn : 0, "%s%s", i ? ", " : "", has[i] ? has[i]->display : "any");
        if (wn >= sizeof w) wn = sizeof w - 1;
        if (hn >= sizeof h) hn = sizeof h - 1;
        if (!targIsAny(has[i])) rawForm = 0;
    }
    if (rawForm)
        snprintf(text, sizeof text, "%s is %s %s<%s>, not %s<%s> (an object keeps the type arguments it was made with: write 'new %s<%s>()').", what, fire_typeArticle(cls), cls, w, cls, h, cls, w);
    else snprintf(text, sizeof text, "%s is %s %s<%s>, not %s<%s>.", what, fire_typeArticle(cls), cls, w, cls, h);
    fireError("ArgumentException", text);
}
/* The same for a generic interface (`IEnumerable<int> e` given a List<string>, DECISIONS Nachtrag 19.12.2026 (3)): the type arguments the class of the object
 * gives the interface - "... is of type IEnumerable<int>, not IEnumerable<string> (an object of class 'List')." (vmTypeArgsFailed: the same text) */
FIRE_COLD FIRE_FN void guardIfaceTypeArgsFailed(Value v, const char* iface, const TArg* const* want, const TArg* const* has, int n, const char* what) {
    char text[900], w[300], h[300], cls[160];
    const char* name = v.kind == K_Class && leafAlive(v) ? className(asObj(v)->cls) : "?";
    const char* tick = strchr(name, '`');
    int i;
    size_t wn = 0, hn = 0;
    w[0] = h[0] = 0;
    for (i = 0; i < n; i++) {
        wn += (size_t)snprintf(w + wn, wn < sizeof w ? sizeof w - wn : 0, "%s%s", i ? ", " : "", want[i] ? want[i]->display : "any");
        hn += (size_t)snprintf(h + hn, hn < sizeof h ? sizeof h - hn : 0, "%s%s", i ? ", " : "", has[i] ? has[i]->display : "any");
        if (wn >= sizeof w) wn = sizeof w - 1;
        if (hn >= sizeof h) hn = sizeof h - 1;
    }
    snprintf(cls, sizeof cls, "%.*s", (int)(tick ? (size_t)(tick - name) : strlen(name)), name);
    snprintf(text, sizeof text, "%s is %s %s<%s>, not %s<%s> (an object of class '%s').", what, fire_typeArticle(iface), iface, w, iface, h, cls);
    fireError("ArgumentException", text);
}

/* An invariant place (a type argument without a declared variance, TYPING 3.1): the same type - `any` wanted takes every type, `any` had (the raw form)
 * only `any`; nested the same (vmTextSame of the VM). */
FIRE_FN int targSameAt(const TArg* w, const TArg* h, int depth) {
    uint32_t k;
    /* (`any` is a type argument of its own: a `List<any>` takes only a `List<any>` - DECISIONS Nachtrag 22.12.2026 (4); `generic List` names no type argument) */
    if (targIsAny(w)) return targIsAny(h);
    if (targIsAny(h)) return 0;
    if (w == h || strcmp(w->display, h->display) == 0) return 1;
    if (!w->nargs || w->nargs != h->nargs || depth > 16 || !w->head || !h->head || strcmp(w->head, h->head) != 0) return 0;
    for (k = 0; k < w->nargs; k++) if (!targSameAt(w->args[k], h->args[k], depth + 1)) return 0;
    return 1;
}
FIRE_FN int targFitsAt(const TArg* w, const TArg* h, int modular, int depth);
/* the type argument `h` at a place of variance `v` ('+' `out`, '-' `in`, else invariant) where `w` is declared */
FIRE_FN int targFitsVar(const TArg* w, const TArg* h, int modular, char v, int depth) {
    if (v == '+') return targFitsAt(w, h, modular, depth);
    if (v == '-') return targFitsAt(h, w, modular, depth);   /* (`in T`: what is had takes what is wanted - an `ISink<int>` is no `ISink<any>`) */
    return targSameAt(w, h, depth);
}
FIRE_FN char targVarianceOf(const TArg* t, uint32_t k) {
    uint32_t i;
    if (!t || !t->variance) return '=';
    for (i = 0; i < k && t->variance[i]; i++) {}
    return t->variance[i] == '+' || t->variance[i] == '-' ? t->variance[i] : '=';
}
/* Is the type argument `h` one where `w` is declared (DeclaredType.TypeArgsFit of the VM, vmTextFits - the same rule, TYPING 2/3): `any` wanted takes
 * everything, `any` had (the raw form) fits only `any`; the same, or a class or an interface that is of it (`isA`: its bases, the interfaces it implements or
 * extends) - its type arguments as that one (`asArg`) compared by the variance `w` declares: invariant (a `List<Dog>` is no `List<Animal>`), `out T` up,
 * `in T` down, nested. What cannot be followed does not fit (P3). `modular`: the texts count (a TArg per module). */
FIRE_FN int targFitsAt(const TArg* w, const TArg* h, int modular, int depth) {
    uint32_t k;
    int same;
    if (targIsAny(w)) return 1;
    if (targIsAny(h)) return 0;
    if (w == h || (modular && strcmp(w->display, h->display) == 0)) return 1;
    same = w->head && h->head && strcmp(w->head, h->head) == 0;
    if (!same && !(h->isA && typeNameIn(w->display, h->isA))) return w->nargs == 0 && strcmp(w->display, h->display) == 0;
    if (!w->nargs || depth > 16) return 1;
    for (k = 0; k < w->nargs; k++) {
        const TArg* hk = same ? (k < h->nargs ? h->args[k] : NULL) : h->asArg ? h->asArg(h, w->head, (int)k) : NULL;
        if (!targFitsVar(w->args[k], hk, modular, targVarianceOf(w, k), depth + 1)) return 0;
    }
    return 1;
}
FIRE_FN int targFits(const TArg* w, const TArg* h, int modular) { return targFitsAt(w, h, modular, 0); }
/* `__type_arg`: the display of a type argument, of one with type arguments its class ("List<int>": List - what Type.Of<T>() names; vmTypeArgText). */
FIRE_FN Value fireTypeArgName(const TArg* t, OwnList* list) {
    const char* lt = strchr(t->display, '<');
    return newStrFromUtf8((const uint8_t*)t->display, lt ? (size_t)(lt - t->display) : strlen(t->display), list);
}
/* targFits from the runtime (objFitsTArgs): with modules (linkage static/shared) every module has a TArg of its own per text, so the texts count - the
 * `List<string>` a library gives a `V` is not the TArg of the `string` the object of another module holds (as the generated checks: `Modular`). */
#ifdef FIRE_MODULES
#define FIRE_TARG_MODULAR 1
#else
#define FIRE_TARG_MODULAR 0
#endif
/* An object for a type argument with type arguments of its own ("List<int>"; its class is checked already): its type arguments as that class fit them. */
FIRE_FN bool fireEnumFitsTA(Value v, const TArg* want);
FIRE_COLD FIRE_FN void guardEnumFailed(Value v, const char* declared, const char* what);
FIRE_NOINLINE FIRE_FN bool objFitsTArgs(Value v, const TArg* ta) {
    uint32_t k;
    if (!ta->nargs) return true;
    /* (an array, a buffer, a string as an IEnumerable<T> or an IReadOnlyList<T> - TYPING 4.8) */
    if ((v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) && ta->head && fireIsEnumViewName(ta->head)) return fireEnumFitsTA(v, ta->args[0]);
    if (v.kind != K_Class || !leafAlive(v) || !ta->objArg) return true;
    for (k = 0; k < ta->nargs; k++) if (!targFitsVar(ta->args[k], ta->objArg(asObj(v), (int)k), FIRE_TARG_MODULAR, targVarianceOf(ta, k), 0)) return false;
    return true;
}
/* "List<any>" for an object given to a `T` that is "List<int>": the type arguments it has as that class (vmGuardType - the same text in the VM) */
FIRE_FN void targObjDisplay(Value v, const TArg* ta, char* out, size_t cap) {
    size_t n;
    uint32_t k;
    const char* lt = strchr(ta->display, '<');
    n = (size_t)snprintf(out, cap, "%.*s<", (int)(lt ? (size_t)(lt - ta->display) : strlen(ta->display)), ta->display);
    for (k = 0; k < ta->nargs && n < cap; k++) {
        const TArg* a = ta->objArg ? ta->objArg(asObj(v), (int)k) : NULL;
        n += (size_t)snprintf(out + n, cap - n, "%s%s", k ? ", " : "", a ? a->display : "any");
    }
    if (n < cap) snprintf(out + n, cap - n, ">");
    else out[cap - 1] = 0;
}

/* `x!List<int>` given an object of the class with other type arguments: castViewFailed with what it has as that class ("List<any>"). */
FIRE_FN void fireEnumViewText(Value v, const char* as, char* out, size_t cap);
FIRE_COLD FIRE_FN void castTArgsFailed(Value v, const TArg* ta) {
    char has[300];
    if (v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) fireEnumViewText(v, ta->display, has, sizeof has);   /* ("IEnumerable<string>": TYPING 4.8) */
    else targObjDisplay(v, ta, has, sizeof has);
    castViewFailed(has, ta->display);
}

/* A declaration with a type parameter (`T value`) whose type argument is known was given something else: "is of type T (int), not String." - for a `T` with
 * type arguments of its own given an object of its class with other ones: "is of type T (List<int>), not List<any>." */
FIRE_COLD FIRE_FN void guardTArgFailed(Value v, const char* param, const TArg* ta, const char* what) {
    char display[300];
    snprintf(display, sizeof display, "%s (%s)", param, ta->display);
    if (ta->nargs && (v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) && ta->holds(v)) { guardEnumFailed(v, display, what); return; }
    if (ta->nargs && v.kind == K_Class && leafAlive(v) && ta->holds(v)) {
        char has[300], text[800];
        targObjDisplay(v, ta, has, sizeof has);
        snprintf(text, sizeof text, "%s is %s %s, not %s.", what, fire_typeArticle(display), display, has);
        fireError("ArgumentException", text);
        return;
    }
    guardClassFailed(v, display, what);
}

/* A declaration with a type parameter: the value fits its type argument; a number of its kind (a whole number for a `float`) is converted into its unit
 * (another dimension: a UnitMismatchException, which leaves the unwinding set); false: it does not fit. */
/* the name of a type argument that is an integer narrower than the program's int: "byte", "int[8]", "int[16] : m" */
FIRE_FN bool fireNarrowIntName(const char* n) {
    if (!strncmp(n, "byte", 4)) return !n[4] || n[4] == ' ' || n[4] == ':';
    if (strncmp(n, "int[", 4)) return false;
#ifdef FIRE_INT16
    return !strncmp(n + 4, "8]", 2);
#else
    if (!strncmp(n + 4, "8]", 2) || !strncmp(n + 4, "16]", 3)) return true;
#ifdef FIRE_INT32
    return false;
#else
    return !strncmp(n + 4, "32]", 3);
#endif
#endif
}
FIRE_FN bool fitsTArg(Value* v, const TArg* ta) {
    if (v->kind == K_Undefined || (ta->holds(*v) && (FIRE_LIKELY(!ta->nargs) || objFitsTArgs(*v, ta))) || (v->kind == K_Class && !leafAlive(*v))) return true;
    if (ta->kind != 0 && (v->kind == ta->kind || (ta->isFloat && v->kind == K_Int))) {
        if (ta->adapt) *v = ta->adapt(*v);
        else if (v->kind == K_Int && ta->isFloat) *v = Float((Real)v->i, v->unit);
        return true;
    }
    return false;
}
/* What a sum of `T`s gives (GuardTopType with the mark of a computed value; vmComputedOf is the VM's): an int computed from integers narrower than the
 * program's int stays an int - true, there is nothing more to check -; a 0 without a unit (nothing was summed up) takes the unit of `T`. */
FIRE_NOINLINE FIRE_FN bool fireComputedOf(Value* v, const TArg* ta) {
    const char* demand;
    uint32_t i;
    if (!ta || !ta->display || (ta->kind != K_Int && ta->kind != K_Float) || (v->kind != K_Int && v->kind != K_Float)) return false;
    demand = strstr(ta->display, " : ");
    if (demand && v->unit == 0 && strncmp(demand + 3, "any", 3) && (v->kind == K_Int ? v->i == 0 : v->f == 0))
        for (i = 1; i < g_udCount; i++) if ((g_ud[i].name && !strcmp(g_ud[i].name, demand + 3)) || (g_ud[i].display && !strcmp(g_ud[i].display, demand + 3))) { v->unit = i; break; }
    return ta->kind == K_Int && v->kind == K_Int && fireNarrowIntName(ta->display);
}
/* fitsTArg of a parameter or a variable (SPEC 2.5): a destroyed object fits only a type argument `any` - the caller throws the DestroyedException. */
FIRE_FN bool fitsTArgLive(Value* v, const TArg* ta) {
    if (v->kind == K_Class && FIRE_UNLIKELY(!leafAlive(*v))) return ta->display && !strcmp(ta->display, "any");
    return fitsTArg(v, ta);
}

/* The type arguments of a `new` or a call that names a type parameter of the running code (`new Box<T>()`): the same list for the same arguments. The
 * generator calls internTArgsV(2, &TA_1, &TA_2) (C89: no compound literals - Open Watcom). */
typedef struct fire_TArgsEntry { struct fire_TArgsEntry* next; uint32_t n; const TArg* a[1]; } fire_TArgsEntry;
extern FIRE_RT_DATA fire_TArgsEntry* g_targsHead;
/* (without the GIL threads intern too: the list only grows - read without a lock, a new entry is added under g_targsM after a second look) */
#if defined(FIRE_NO_GIL) && (defined(__GNUC__) || defined(__clang__))
#define FIRE_TARGS_HEAD() __atomic_load_n(&g_targsHead, __ATOMIC_ACQUIRE)
#define FIRE_TARGS_PUBLISH(e) __atomic_store_n(&g_targsHead, (e), __ATOMIC_RELEASE)
#else
#define FIRE_TARGS_HEAD() (g_targsHead)
#define FIRE_TARGS_PUBLISH(e) (g_targsHead = (e))
#endif
#ifdef FIRE_NO_GIL
extern FIRE_RT_DATA fire_mutex g_targsM;
#endif
FIRE_FN TArgs findTArgs(fire_TArgsEntry* e, const TArg* const* items, uint32_t n) {
    uint32_t i;
    for (; e; e = e->next) {
        if (e->n != n) continue;
        i = 0;
        while (i < n && e->a[i] == items[i]) i++;
        if (i == n) return e->a;
    }
    return NULL;
}
FIRE_FN TArgs internTArgsN(const TArg* const* items, uint32_t n) {
    fire_TArgsEntry* e;
    TArgs found = findTArgs(FIRE_TARGS_HEAD(), items, n);
    uint32_t i;
    if (found) return found;
#ifdef FIRE_NO_GIL
    fire_mutex_lock(&g_targsM);
    if ((found = findTArgs(FIRE_TARGS_HEAD(), items, n)) != NULL) { fire_mutex_unlock(&g_targsM); return found; }
#endif
    e = (fire_TArgsEntry*)fire_malloc(sizeof(fire_TArgsEntry) + (n > 0 ? n - 1 : 0) * sizeof(const TArg*));
    if (FIRE_UNLIKELY(!e)) allocFailed();
    e->n = n;
    for (i = 0; i < n; i++) e->a[i] = items[i];
    e->next = g_targsHead;
    FIRE_TARGS_PUBLISH(e);
#ifdef FIRE_NO_GIL
    fire_mutex_unlock(&g_targsM);
#endif
    return e->a;
}
#define FIRE_TARGS_MAX 16
FIRE_FN TArgs internTArgsV(uint32_t n, ...) {
    const TArg* items[FIRE_TARGS_MAX];
    va_list ap;
    uint32_t i;
    if (FIRE_UNLIKELY(n > FIRE_TARGS_MAX)) fatal("More than 16 type arguments.");
    va_start(ap, n);
    for (i = 0; i < n; i++) items[i] = va_arg(ap, const TArg*);
    va_end(ap);
    return internTArgsN(items, n);
}
/* A type argument with type arguments of its own that the code makes at run time (`new List<List<T>>()`, the type arguments a class gives an interface
 * `IEnumerable<KeyValuePair<K, V>>`): `tmpl` the TArg of its class ("List"), the type arguments (NULL: `any`). The same TArg for the same ones (interned,
 * never freed); its display "List<int>" as the VM writes it (vmTTextDisplayAt). DECISIONS Nachtrag 19.12.2026 (3). */
typedef struct fire_TArgComposed { struct fire_TArgComposed* next; TArg ta; } fire_TArgComposed;
extern FIRE_RT_DATA fire_TArgComposed* g_targsComposed;
/* the entry of g_arrClasses for the arrays of a composed type argument (`new T[n]` in the `List<Box<T>>` of a `Shelf<Dog>`): the one of that very type
 * ("Box<Dog>") - the template's is that of a `Box<any>`. A program that does not name the type has none: made here from the entry of the class alone ("Box")
 * and the TArg; the table is then a copy with room for more, the one before stays for who reads it. 0: the class has no entry. */
extern FIRE_RT_DATA const ArrClass* g_arrClassesOwn;
extern FIRE_RT_DATA uint32_t g_arrClassRoom;
FIRE_FN uint32_t fire_arrClassOfComposed(const TArg* ta) {
    const char* display = ta->display;
    size_t headLen = (size_t)(strchr(display, '<') - display);
    uint32_t i, head = 0;
    ArrClass entry;
    for (i = 0; i < g_arrClassCount; i++) {
        const char* d = g_arrClasses[i].display;
        if (!strcmp(d, display)) return i + 1;
        if (!head && !strncmp(d, display, headLen) && !d[headLen]) head = i + 1;
    }
    if (!head) return 0;
    entry = g_arrClasses[head - 1];
    entry.display = display;
    entry.targ = ta;
    if (g_arrClasses != g_arrClassesOwn || g_arrClassCount == g_arrClassRoom) {
        uint32_t room = g_arrClassCount * 2 + 4;
        ArrClass* t = (ArrClass*)fire_malloc(room * sizeof(ArrClass));
        if (FIRE_UNLIKELY(!t)) allocFailed();
        memcpy(t, g_arrClasses, g_arrClassCount * sizeof(ArrClass));
        t[g_arrClassCount] = entry;
        g_arrClassesOwn = g_arrClasses = t;
        g_arrClassRoom = room;
    } else ((ArrClass*)g_arrClassesOwn)[g_arrClassCount] = entry;
    return ++g_arrClassCount;
}
FIRE_FN const TArg* fireTArgComposeN(const TArg* tmpl, const TArg* const* items, uint32_t n) {
    TArgs args;
    fire_TArgComposed* e;
    size_t len, at;
    uint32_t i;
    char* display;
    const char* lt;
    if (!tmpl) return NULL;
    args = internTArgsN(items, n);
    for (e = g_targsComposed; e; e = e->next) if (e->ta.args == args && e->ta.head == tmpl->head && e->ta.holds == tmpl->holds) return &e->ta;
#ifdef FIRE_NO_GIL
    fire_mutex_lock(&g_targsM);
    for (e = g_targsComposed; e; e = e->next) if (e->ta.args == args && e->ta.head == tmpl->head && e->ta.holds == tmpl->holds) { fire_mutex_unlock(&g_targsM); return &e->ta; }
#endif
    lt = strchr(tmpl->display, '<');
    len = (lt ? (size_t)(lt - tmpl->display) : strlen(tmpl->display)) + 3;
    for (i = 0; i < n; i++) len += (items[i] ? strlen(items[i]->display) : 3) + 2;
    e = (fire_TArgComposed*)fire_malloc(sizeof *e);
    display = (char*)fire_malloc(len);
    if (FIRE_UNLIKELY(!e || !display)) allocFailed();
    at = (size_t)snprintf(display, len, "%.*s<", (int)(lt ? (size_t)(lt - tmpl->display) : strlen(tmpl->display)), tmpl->display);
    for (i = 0; i < n; i++) at += (size_t)snprintf(display + at, len - at, "%s%s", i ? ", " : "", items[i] ? items[i]->display : "any");
    snprintf(display + at, len - at, ">");
    e->ta = *tmpl;
    e->ta.display = display;
    e->ta.kind = 0; e->ta.adapt = NULL; e->ta.isFloat = false;
    e->ta.args = args;
    e->ta.nargs = n;
    if (tmpl->arrClass) {
        e->ta.arrMap = NULL;
        e->ta.arrClass = fire_arrClassOfComposed(&e->ta);
        if (!e->ta.arrClass) e->ta.arrElem = 0;
    }
    e->next = g_targsComposed;
    g_targsComposed = e;
#ifdef FIRE_NO_GIL
    fire_mutex_unlock(&g_targsM);
#endif
    return &e->ta;
}
FIRE_FN const TArg* fireTArgCompose(const TArg* tmpl, uint32_t n, ...) {
    const TArg* items[FIRE_TARGS_MAX];
    va_list ap;
    uint32_t i;
    if (FIRE_UNLIKELY(n > FIRE_TARGS_MAX)) fatal("More than 16 type arguments.");
    va_start(ap, n);
    for (i = 0; i < n; i++) items[i] = va_arg(ap, const TArg*);
    va_end(ap);
    return fireTArgComposeN(tmpl, items, n);
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Exceptions (SPEC 7): throw, try/catch/finally and resume.
 *
 * A throw does not unwind by itself. `throwValue` walks the handler stack from the top (the innermost active `try`):
 *  * a handler with a matching catch clause runs that catch block *on top of the throw site* (a callback into the function that owns the `try`), so the frames
 *    of the throw site are still alive and `resume(value)` can continue there;
 *  * a handler without a match - or a finally-only handler - is not entered directly: the frames above its function are unwound first (status flag `g_unwind`,
 *    every generated function cleans up its scopes and returns), and its function then rethrows (after running its `finally`).
 * When a catch block ends it leaves through `g_unwind` as well: jump to the code after the `try`, `return`, or resume.
 * --------------------------------------------------------------------------------------------------------------------- */
/* The test of the generated code after each call that can throw: an exception unwinds - to the label `l` (the cleanup of the scopes, NATIVE_BACKEND.md) */
#define FIRE_UW(l) do { if (FIRE_UNLIKELY(g_unwind.active)) goto l; } while (0)
typedef struct HandlerInfo {
    uint32_t ncatch;
    const int32_t* types;   /* per catch clause: the type id for excMatches, -1 = catches everything */
    uint8_t hasFinally;
    const int32_t* typeMap; /* a library module (ROADMAP 9): its type ids -> those of the program (fire_exct_M); NULL: the ids are the program's */
} HandlerInfo;
#define FIRE_HANDLER_TYPE(info, i) ((info)->typeMap && (info)->types[i] >= 0 ? (info)->typeMap[(info)->types[i]] : (info)->types[i])

struct Handler {
    Handler* prev;
    const HandlerInfo* info;
    void (*fn)(void* ctx, uint32_t catchIndex, Value exception);   /* runs the catch block (generated: a function that gets the frame of its function) */
    void* ctx;
    Handler* origin;      /* the handler this one stands for (a finally-only handler stands for the one that is running its catch) */
    uint8_t finallyOnly;
};

/* Does the exception match the catch type (`typeId` as stored in HandlerInfo.types; FIRE_EXC_ANY: `Exception`)? The descriptor of its class lists its types. */
FIRE_RT_FN bool excMatches(Value exception, int32_t typeId);
/* Generated: builds an IndexOutOfBoundsException (message, index, length) owned by the global scope. */
FIRE_HOST_EXTERN Value makeIndexError(Value message, int64_t index, int64_t length);
/* Generated: builds a UnitMismatchException (message, expected unit, actual unit) owned by the global scope. */
FIRE_HOST_EXTERN Value makeUnitError(Value message, Value expected, Value actual);

FIRE_FN void pushHandler(Handler* h) { h->prev = g_handlers; h->origin = h; h->finallyOnly = 0; g_handlers = h; }
FIRE_FN void popHandler(void) { g_handlers = g_handlers->prev; }
FIRE_FN void clearUnwind(void) { g_unwind.active = 0; g_unwind.kind = UW_NONE; g_unwind.target = NULL; }
FIRE_FN void unwindTo(uint8_t kind, Handler* target, Value value, uint32_t label) {
    g_unwind.active = 1; g_unwind.kind = kind; g_unwind.target = target ? target->origin : NULL; g_unwind.value = value; g_unwind.label = label;
}
/* Leaving a catch block: continue at `label` in the function that owns the handler. */
FIRE_FN void exitJump(Handler* h, uint32_t label) { unwindTo(UW_JUMP, h, Undef(), label); }
/* `return` from inside a catch block: the function that owns the handler returns `value`. */
FIRE_FN void exitReturn(Handler* h, Value value) { unwindTo(UW_RETURN, h, value, 0); }

/* A throw whose catch block may still call resume (innermost record first). */
struct Pending {
    Pending* prev;
    Value exception;
    uint64_t token;
    uint8_t resumable;
    uint8_t cleared;
};

FIRE_FN void takeGlobal(Obj* o) {
    if (o->h.owner) ownUnlink(&o->h);
    ownLink(g_globalOwn, &o->h);
}
/* A thrown exception belongs to nobody while it travels (SPEC 2.1, docs/spec/BYTECODE.md "Eigentum der Exception"): the throw takes it from its owner
 * (excTravel - a scope of the throw site, the catch variable of a handler that throws it again, the global scope for the ones the runtime makes), so that
 * the scopes that are left on the way up do not destroy it; the catch block that takes it owns it in the scope of its handler (excCatch) and it dies with
 * that scope. One that nobody takes any more - reported, or replaced - goes by excDiscard. */
FIRE_FN void excTravel(Obj* o) {
    if (o->h.owner) ownUnlink(&o->h);
}
FIRE_FN void excCatch(Value e, OwnList* scope) {
    Owned* o = ownedOf(e);
    if (o && !o->owner) ownLink(scope, o);
}
/* The exception that travels through a `finally` (the completion of kind "throw") belongs to the scope of the block of the finally while it runs (`hold`: at its
 * start; not hold: at its normal end the exception is taken out again and goes on): a block that is left by its own `return` or `throw` drops the exception, which
 * dies with that scope - after what the block declared, before the scopes around it (SPEC 7.6). */
FIRE_FN void finallyHold(Value exception, OwnList* scope, bool hold) {
    Owned* o = exception.kind == K_Class ? ownedOf(exception) : NULL;
    if (!o) return;
    if (hold) { if (!o->owner) ownLink(scope, o); }
    else if (o->owner == scope) ownUnlink(o);
}
/* An exception that nobody takes any more (it was reported - a callback, a thread - or a finally replaced it): destroyed with what it owns, destructors run. */
FIRE_FN void excDiscard(Value e) {
    Owned* o = e.kind == K_Class ? ownedOf(e) : NULL;
    OwnList l;
    if (!o || o->owner) return;
    l = scopeList(0xFFFFFFFFu);
    ownLink(&l, o);
    leave(&l);
}

/* The index of the field `message` of an object of the class, -1 when the class has none (the descriptor of the class). */
FIRE_RT_FN int32_t excMessageIndex(uint32_t cls);

/* ---- Stack traces (docs/spec/STACKTRACE.md): the frames of the first throw of an exception, innermost first, as (function, line) pairs - the function a
 * static descriptor (its name, its file as the trace shows it: relative to the folder of the program's first source, NULL for the prelude). Taken where the
 * exception is thrown (throwValueR: the VM in C walks its frames, fire_vmTraceThrow), kept on the object (ObjExt.trace) and formatted only when someone reads
 * it - the same text as the VM in C# (ExceptionTrace.Format): `   at Store.Find (main.fire:16)`, `(main.fire)` without lines (`calls`) or with line 0,
 * `(prelude)`; at most 64 frames (48 innermost, `   ... N more frames ...`, 16 outermost); a section of a thread ends with its line (`in thread 'Fire #1',
 * started at main.fire:40`), the section of a wait follows `   --- awaited at ---`. */
struct FireFnInfo { const char* name; const char* file; };
/* The file of the frame of a native that calls back into fire (fire_cbCall): `   at __GRPHWinTick (native)`; e.Frames: the file "(native)", line 0. */
#define FIRE_TRACE_NATIVE_FILE "\001native"
#define FIRE_TRACE_IS_NATIVE(file) ((file) != NULL && (file)[0] == '\001')
/* The native build (docs/spec/STACKTRACE.md section 13): every fire function that can throw keeps a frame on the C stack - its descriptor and the line it
 * is at (stored where a line begins and at every jump target, the places of the line table) - linked to the frame of its caller (g_traceTop, a value of
 * the strand). The function pushes it at its start (FIRE_TF_ENTER) and takes it off at every return (FIRE_TF_LEAVE); a catch block makes the frame of the
 * function that owns its `try` the top while it runs (FIRE_TF_CATCH ... FIRE_TF_CATCH_END), so a throw in it does not show the frames of the first throw
 * site. throwValueR walks the chain at the first throw of an exception. */
struct FireTFrame { struct FireTFrame* prev; const FireFnInfo* fn; int32_t line; };
#define FIRE_TF_ENTER(f, d) ((f).prev = g_traceTop, (f).fn = (d), g_traceTop = &(f))   /* (the line: the code stores it before its first instruction where it is read - in a file, with lines) */
#define FIRE_TF_LEAVE(f) (g_traceTop = (f).prev)
#define FIRE_TF_CATCH(f) FireTFrame* const tfTop_ = g_traceTop; const FireFnInfo* const tfFn_ = (f).fn; int32_t const tfLine_ = (f).line; g_traceTop = &(f); \
    (void)tfTop_; (void)tfFn_; (void)tfLine_
#define FIRE_TF_CATCH_END(f) ((f).fn = tfFn_, (f).line = tfLine_, g_traceTop = tfTop_)
/* Around the call of a native of a package or a bridge (generated): the native whose callbacks get its frame (fire_cbCall). */
#define FIRE_TF_NAT(n) do { static const FireFnInfo nI_ = { n, FIRE_TRACE_NATIVE_FILE }; g_traceNat = &nI_; } while (0)
#define FIRE_TF_NAT_END() (g_traceNat = NULL)
typedef struct FireTraceFrame { const FireFnInfo* fn; int32_t line; } FireTraceFrame;
typedef struct FireTrace {
    fire_atomic32 refs;
    uint32_t n;              /* the frames kept */
    uint32_t omitted;        /* the frames left out between frames[FIRE_TRACE_INNER - 1] and frames[FIRE_TRACE_INNER] */
    char* trailer;           /* the line that ends the section (a thread's), malloc'ed; NULL: none */
    struct FireTrace* next;  /* the section of a wait (`--- awaited at ---`) */
    FireTraceFrame frames[1];
} FireTrace;
#define FIRE_TRACE_MAX 64
#define FIRE_TRACE_INNER 48
#define FIRE_TRACE_OUTER 16
#define FIRE_TRACE_SECTIONS 4
enum { FIRE_TRACE_OFF, FIRE_TRACE_CALLS, FIRE_TRACE_LINES };
/* What the program shows (`#stacktrace`): FIRE_TRACE_*. */
extern FIRE_RT_DATA int g_stackTrace;

/* A trace for a stack of `total` frames (the caller fills frames[0..n), see fire_traceSlot). */
FIRE_FN FireTrace* fire_traceNew(uint32_t total, const char* trailer) {
    uint32_t n = total > FIRE_TRACE_MAX ? FIRE_TRACE_MAX : total;
    FireTrace* t = (FireTrace*)fire_malloc(sizeof(FireTrace) + (n > 0 ? n - 1 : 0) * sizeof(FireTraceFrame));
    if (FIRE_UNLIKELY(!t)) outOfMemory();
    t->refs.v = 1;
    t->n = n;
    t->omitted = total - n;
    t->trailer = NULL;
    if (trailer) {
        size_t len = strlen(trailer);
        t->trailer = (char*)fire_malloc(len + 1);
        if (t->trailer) memcpy(t->trailer, trailer, len + 1);
    }
    t->next = NULL;
    return t;
}
/* Where frame `i` of a stack of `total` frames (0: the throw site) goes in the trace; NULL: it is one of those left out. */
FIRE_FN FireTraceFrame* fire_traceSlot(FireTrace* t, uint32_t i) {
    if (t->omitted == 0) return i < t->n ? &t->frames[i] : NULL;
    if (i < FIRE_TRACE_INNER) return &t->frames[i];
    if (i >= FIRE_TRACE_INNER + t->omitted) return &t->frames[i - t->omitted];
    return NULL;
}
FIRE_FN void fire_traceRetain(FireTrace* t) { if (t) fire_atomic_add(&t->refs, 1); }
FIRE_FN void fire_traceRelease(FireTrace* t) {
    while (t && fire_atomic_addAcqRel(&t->refs, (uint32_t)-1) == 1) {
        FireTrace* next = t->next;
        free(t->trailer);
        free(t);
        t = next;
    }
}
FIRE_FN FireTrace* fire_traceOf(const Obj* o) { return o->ext ? o->ext->trace : NULL; }
/* A copy of an exception shares the trace of the original. */
FIRE_FN void fire_traceShare(Obj* to, const Obj* from) {
    FireTrace* t = fire_traceOf(from);
    if (!t || fire_traceOf(to) == t) return;
    fire_traceRetain(t);
    if (objExt(to)->trace) fire_traceRelease(to->ext->trace);
    to->ext->trace = t;
}
/* The first throw gives the exception its trace (takes `t`; an exception that has one keeps it - a rethrow, a finally). */
FIRE_FN void fire_traceSet(Obj* o, FireTrace* t) {
    if (fire_traceOf(o)) { fire_traceRelease(t); return; }
    objExt(o)->trace = t;
}
/* The exception of a task thrown again where it is awaited: its trace gets `t` as a section behind its last one (at most FIRE_TRACE_SECTIONS); without a trace
 * `t` is its trace. The sections are shared with the copies: the chain is copied, not changed. */
FIRE_FN void fire_traceAwaited(Obj* o, FireTrace* t) {
    FireTrace* old = fire_traceOf(o);
    FireTrace *head = NULL, **tail = &head, *s;
    uint32_t depth = 0;
    if (!old) { objExt(o)->trace = t; return; }
    for (s = old; s; s = s->next) depth++;
    if (depth >= FIRE_TRACE_SECTIONS) { fire_traceRelease(t); return; }
    for (s = old; s; s = s->next) {   /* (a new chain: each section copied, the frames point to the same descriptors) */
        FireTrace* c = fire_traceNew(s->n + s->omitted, s->trailer);
        memcpy(c->frames, s->frames, s->n * sizeof(FireTraceFrame));
        c->n = s->n; c->omitted = s->omitted;
        *tail = c; tail = &c->next;
    }
    *tail = t;
    fire_traceRelease(old);
    o->ext->trace = head;
}

/* A growing text (the formatted trace). */
typedef struct FireTraceText { char* p; size_t n, cap; } FireTraceText;
FIRE_FN void fire_traceAdd(FireTraceText* b, const char* s, size_t len) {
    if (b->n + len + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 256;
        char* p;
        while (cap < b->n + len + 1) cap *= 2;
        p = (char*)fire_realloc(b->p, cap);
        if (!p) return;
        b->p = p; b->cap = cap;
    }
    memcpy(b->p + b->n, s, len);
    b->n += len;
    b->p[b->n] = 0;
}
FIRE_FN void fire_traceAddS(FireTraceText* b, const char* s) { fire_traceAdd(b, s, strlen(s)); }
/* What stands in the brackets of a frame: `main.fire:16`, `main.fire` (without lines, or line 0), `prelude`. A negative line is a frame on entry (the code a
 * function runs before its first line, the checks of its parameters): the first line of the function - fire_traceFormat writes `(entry)` before it. */
FIRE_FN void fire_traceWhere(FireTraceText* b, const char* file, int32_t line, int mode) {
    char num[24];
    if (!file) { fire_traceAddS(b, "prelude"); return; }
    if (FIRE_TRACE_IS_NATIVE(file)) { fire_traceAddS(b, file + 1); return; }
    fire_traceAddS(b, file);
    if (line < 0) line = -line;
    if (mode == FIRE_TRACE_LINES && line > 0) { snprintf(num, sizeof num, ":%ld", (long)line); fire_traceAddS(b, num); }
}
/* The lines of the trace, each ended by a line feed (malloc'ed; NULL: no trace, or `#stacktrace off`). */
FIRE_FN char* fire_traceFormat(const FireTrace* t, int mode) {
    FireTraceText b = { NULL, 0, 0 };
    const FireTrace* s;
    uint32_t i;
    char num[64];
    if (!t || mode == FIRE_TRACE_OFF) return NULL;
    for (s = t; s; s = s->next) {
        if (s != t) fire_traceAddS(&b, "   --- awaited at ---\n");
        for (i = 0; i < s->n; i++) {
            if (s->omitted > 0 && i == FIRE_TRACE_INNER) { snprintf(num, sizeof num, "   ... %lu more frames ...\n", (unsigned long)s->omitted); fire_traceAddS(&b, num); }
            fire_traceAddS(&b, "   at ");
            fire_traceAddS(&b, s->frames[i].fn && s->frames[i].fn->name ? s->frames[i].fn->name : "?");
            if (s->frames[i].line < 0) fire_traceAddS(&b, " (entry)");   /* (thrown on entry, before its first line: `at Runner.Execute (entry) (main.fire:3)`) */
            fire_traceAddS(&b, " (");
            fire_traceWhere(&b, s->frames[i].fn ? s->frames[i].fn->file : NULL, s->frames[i].line, mode);
            fire_traceAddS(&b, ")\n");
        }
        if (s->trailer) { fire_traceAddS(&b, "   "); fire_traceAddS(&b, s->trailer); fire_traceAddS(&b, "\n"); }
    }
    if (!b.p) fire_traceAddS(&b, "");
    return b.p;
}
/* The frames of a trace, all sections together (`e.Frames`). */
FIRE_FN uint32_t fire_traceCount(const FireTrace* t) { uint32_t n = 0; for (; t; t = t->next) n += t->n; return n; }
FIRE_FN const FireTraceFrame* fire_traceFrameAt(const FireTrace* t, uint32_t i) {
    for (; t; t = t->next) { if (i < t->n) return &t->frames[i]; i -= t->n; }
    return NULL;
}
#ifdef FIRE_VM
/* The VM in C: the throw of `o` - it takes the stack of the VM as the trace of `o` if `o` has none (vm_run.c). */
void fire_vmTraceThrow(Obj* o);
/* The exception of a task thrown again where it is awaited (a Completion, the reply of an actor or a job): the stack of the waiting one as a section. */
void fire_vmTraceAwaited(Obj* o);
#define fire_traceAwaitedHere(o) fire_vmTraceAwaited(o)
FIRE_FN void fire_tracePrintHere(void) { }
FIRE_FN char* fire_traceTextHere(void) { return NULL; }
#else
/* The native build: the frames of this strand as a trace (innermost first; the thread's line at its end). */
FIRE_COLD FIRE_FN FireTrace* fire_traceCapture(void) {
    const FireTFrame* const top = g_traceTop;
    const FireTFrame* f;
    uint32_t total = 0, k = 0;
    bool lines = g_stackTrace == FIRE_TRACE_LINES;
    FireTrace* t;
    /* (the base frame of the main program is not part of the stack while its globals are destroyed - the VM has no frame there either) */
#define FIRE_TRACE_SKIP(f) (!(f)->fn || (g_halting && !(f)->prev && (f)->fn->name && !strcmp((f)->fn->name, "<main>")))
    for (f = top; f; f = f->prev) if (!FIRE_TRACE_SKIP(f)) total++;   /* (no descriptor: the cut base of a handler of the group that waited - fire_groupCall) */
    t = fire_traceNew(total, g_traceTrailer);
    for (f = top; f; f = f->prev) {
        FireTraceFrame* slot;
        if (FIRE_TRACE_SKIP(f)) continue;
        slot = total <= FIRE_TRACE_MAX ? &t->frames[k] : fire_traceSlot(t, k);
        k++;
        if (!slot) continue;
        slot->fn = f->fn;
        slot->line = lines && f->fn && f->fn->file ? f->line : 0;   /* (read only where the code stores it: in a file, with lines) */
    }
    return t;
}
/* A program without exceptions ends at a run-time error (fatalException): the text of its frames (malloc'd; NULL: none). */
FIRE_COLD FIRE_FN char* fire_traceTextHere(void) {
    FireTrace* t;
    char* text;
    if (!g_traceTop) return NULL;
    t = fire_traceCapture();
    text = fire_traceFormat(t, g_stackTrace);
    fire_traceRelease(t);
    return text;
}
/* ... and to stderr. */
FIRE_COLD FIRE_FN void fire_tracePrintHere(void) {
    char* text = fire_traceTextHere();
    if (text) { fputs(text, stderr); free(text); }
}
/* The first throw of `o`: the frames as its trace (without frames - `#stacktrace off`, code built without them - none). */
FIRE_FN void fire_traceThrowHere(Obj* o) {
    if (FIRE_UNLIKELY(g_traceTop != NULL) && !fire_traceOf(o)) fire_traceSet(o, fire_traceCapture());
}
/* The exception of a task thrown again where it is awaited: the frames of the waiting one as a section of its trace. */
FIRE_FN void fire_traceAwaitedHere(Obj* o) {
    if (g_traceTop) fire_traceAwaited(o, fire_traceCapture());
}
#endif
/* An exception that nothing catches: the text of the VM (UncaughtScriptException) - the class and the text of the field `message`. */
FIRE_COLD FIRE_FN void reportUnhandledIn(Value exception, const char* before, const char* after) {
    Obj* o = asObj(exception);
    int32_t index = excMessageIndex(o->cls);
    char text[1024];
    if (index < 0) snprintf(text, sizeof text, "(no 'message' field)");
    else {
        Value m = objFields(o)[index];
        if (m.kind != K_String) {
            OwnList scratch;
            ownListInit(&scratch, 0, NULL);
            m = toStringValue(m, &scratch);
        }
        strToUtf8(m, text, sizeof text);
    }
    fflush(stdout);
    fprintf(stderr, "%sUnhandled exception of type '%s': %s%s\n", before, className(o->cls), text, after);
    if (!*before) {   /* (an exception that ends the program or a thread: its trace below the line; a callback's report is one line) */
        char* trace = fire_traceFormat(fire_traceOf(o), g_stackTrace);
        if (trace) fputs(trace, stderr);
#if !defined(FIRE_LIBRARY)
        {   /* (the program ends: a program with a window shows it and offers to save it - docs/spec/STACKTRACE.md section 15) */
            char first[1200];
            snprintf(first, sizeof first, "Unhandled exception of type '%s': %s", className(o->cls), text);
            fflush(stderr);
            fire_crashOffer(first, trace);
        }
#endif
        free(trace);
    }
}
FIRE_COLD FIRE_FN void reportUnhandled(Value exception) { reportUnhandledIn(exception, "", ""); }
/* An exception that is thrown while the program is torn down and that nothing can catch any more: a destructor of the globals that throws at the normal end, or one
 * that throws after the program failed already (SPEC 7.6; docs/language/14-exceptions.md). Code that runs there is not safe any more, so it is **dropped without a
 * message** - in a Debug build (the VM's mode Debug, a native `-m debug`) one line on the error output says that it was dropped. The exit code is not changed by it. */
#ifdef FIRE_VM
bool fire_vmDebugMode(void);   /* (vm_core.c: the program runs in the mode Debug) */
#endif
FIRE_COLD FIRE_FN void reportDroppedAtEnd(Value exception) {
#if defined(FIRE_VM)
    if (fire_vmDebugMode()) reportUnhandledIn(exception, "(dropped while the program ends: ", ")");
#elif defined(FIRE_DEBUG)
    reportUnhandledIn(exception, "(dropped while the program ends: ", ")");
#else
    (void)exception;
#endif
}

/* A text of the traces (UTF-8) as a string of `list` (the runtime's other helpers for it are not in every build: a package's library has only these). */
FIRE_FN Value fire_traceStr(const char* utf8, OwnList* list) {
    size_t n = strlen(utf8), i = 0;
    uint32_t k = 0;
    fire_char16 small[256];
    fire_char16* d = n <= 256 ? small : (fire_char16*)fire_malloc(n * sizeof(fire_char16));
    Value r;
    if (!d) outOfMemory();
    while (i < n) {
        uint32_t c = (unsigned char)utf8[i++];
        if (c >= 0xC0 && c < 0xE0 && i < n) c = ((c & 0x1F) << 6) | ((unsigned char)utf8[i++] & 0x3F);
        else if (c >= 0xE0 && c < 0xF0 && i + 1 < n) { c = ((c & 0x0F) << 12) | (((unsigned char)utf8[i] & 0x3F) << 6) | ((unsigned char)utf8[i + 1] & 0x3F); i += 2; }
        else if (c >= 0xF0 && i + 2 < n) {
            c = ((c & 0x07) << 18) | (((unsigned char)utf8[i] & 0x3F) << 12) | (((unsigned char)utf8[i + 1] & 0x3F) << 6) | ((unsigned char)utf8[i + 2] & 0x3F);
            i += 3;
            c -= 0x10000;
            d[k++] = (fire_char16)(0xD800 + (c >> 10));
            c = 0xDC00 + (c & 0x3FF);
        }
        d[k++] = (fire_char16)c;
    }
    r = newStrFrom(d, k, list);
    if (d != small) free(d);
    return r;
}
FIRE_FN bool fire_isExceptionObj(const Obj* o) { return o->cls < g_classDescCount && (g_classDescs[o->cls].flags & 2u) != 0; }
FIRE_FN Value fire_exceptionText(Value v, OwnList* list) {
    Obj* o = asObj(v);
    int32_t index = excMessageIndex(o->cls);
    const char* cls = className(o->cls);
    Value m = index >= 0 ? objFields(o)[index] : Undef();
    Value msg = m.kind == K_String ? m : index >= 0 ? toStringValue(m, list) : fire_traceStr("", list);
    uint32_t cn = (uint32_t)strlen(cls), mn = strOf(msg)->length;
    Str* s = allocStr(cn + 2 + mn, list);
    fire_char16* d = strChars(s);
    widenAscii(cls, cn, d);
    d[cn] = (fire_char16)':'; d[cn + 1] = (fire_char16)' ';
    memcpy(d + cn + 2, strOf(msg)->data, mn * sizeof(fire_char16));
    return StrV(s);
}
/* `__EnvCall(9, e)`: the text of `e.StackTrace` ("" without a trace or with `#stacktrace off`). */
FIRE_FN Value fire_exc_trace(Value e, OwnList* list) {
    char* text = e.kind == K_Class && leafAlive(e) ? fire_traceFormat(fire_traceOf(asObj(e)), g_stackTrace) : NULL;
    Value r;
    if (text && *text) text[strlen(text) - 1] = 0;   /* (the lines without the last line feed) */
    r = fire_traceStr(text ? text : "", list);
    free(text);
    return r;
}
/* `__EnvCall(11, e)`: `await [ ... ]` throws the exception of a task again - its trace gets the section of the waiting one. */
FIRE_FN void fire_exc_awaited(Value e) {
    if (e.kind == K_Class && leafAlive(e) && g_stackTrace != FIRE_TRACE_OFF) fire_traceAwaitedHere(asObj(e));
}
/* `__EnvCall(10, e, ...)`: (e, -1) the number of frames of `e.Frames`; (e, i, part) of frame i the function (0), the file (1, "" for the prelude), the line (2,
 * 0 without lines). */
FIRE_FN Value fire_exc_frames(Value e, Value index, Value part, OwnList* list) {
    const FireTrace* t = e.kind == K_Class && leafAlive(e) && g_stackTrace != FIRE_TRACE_OFF ? fire_traceOf(asObj(e)) : NULL;
    const FireTraceFrame* f;
    if (index.kind != K_Int || index.i < 0) return Int((int64_t)fire_traceCount(t));
    f = fire_traceFrameAt(t, (uint32_t)index.i);
    if (!f) return Undef();
    if (part.kind == K_Int && part.i == 1) return fire_traceStr(f->fn && f->fn->file ? (FIRE_TRACE_IS_NATIVE(f->fn->file) ? "(native)" : f->fn->file) : "", list);
    if (part.kind == K_Int && part.i == 2) return Int(g_stackTrace == FIRE_TRACE_LINES && f->fn && f->fn->file && !FIRE_TRACE_IS_NATIVE(f->fn->file) ? (f->line < 0 ? -f->line : f->line) : 0);
    return fire_traceStr(f->fn && f->fn->name ? f->fn->name : "?", list);
}

#ifdef FIRE_THREADS
FIRE_FN Value threadUnhandled(Value exception);
FIRE_FN Value jobUnhandled(Value exception);
#endif

/* `throw exception`. Returns the resume value if the exception is resumed at this very point; otherwise it returns with `g_unwind.active` set and the caller
 * has to unwind (the generated code checks the flag after every call). `throwValue(x)` is resumable, `throwValue(x, false)` (a rethrow) is not. */
#ifdef FIRE_DEBUG
FIRE_RT_FN int fire_dbgUnhandled(Value exception);
FIRE_RT_FN void fire_dbgThrown(Value exception);
FIRE_RT_FN void fire_dbgRet(DbgFrame* caller);
/* Would a catch block of this thread take the exception (VM.WouldBeCaught)? */
FIRE_FN bool wouldBeCaught(Value exception) {
    Handler* h;
    uint32_t i;
    for (h = g_handlers; h; h = h->prev)
        if (!h->finallyOnly)
            for (i = 0; i < h->info->ncatch; i++)
                if (h->info->types[i] < 0 || excMatches(exception, FIRE_HANDLER_TYPE(h->info, i))) return true;
    return false;
}
#endif
#ifdef FIRE_TASKS
FIRE_FN void fire_dedicateCaught(Handler* h);
#endif
#ifdef FIRE_THREADS
FIRE_FN void fire_untilCaught(Handler* h);
#endif
#if defined(FIRE_EXCEPTIONS) && !defined(FIRE_VM) && !defined(FIRE_LIBRARY)
/* An exception that nothing catches in the main program (reported already): the program ends - the stack unwinds like with `leave` (the generated functions
 * leave their scopes and return, destructors run), the end of the program destroys the globals, the exit code is 1. The exception belongs to the global scope
 * (it dies with it, after what the program made); the other threads leave like with `terminate(1)`. */
#ifdef FIRE_THREADS
FIRE_FN void terminateRequest(Value v);
#endif
FIRE_FN void fire_failEnd(Value exception) {
    /* (the first exception that nothing catches fails the program: exit code 1, the other threads leave. One that comes while the program is torn down - a destructor
     * at the end, a second one after the failure - is dropped: it changes neither the exit code nor the threads) */
    bool first = !g_failExit && !g_halting;
    if (first) g_failExit = 1;
    if (first && leafAlive(exception)) takeGlobal(asObj(exception));   /* (the first one dies with the global scope, last; a dropped one dies at once, below) */
#ifdef FIRE_THREADS
    if (first) terminateRequest(Int(1));
#endif
    g_leaving = 1;
    unwindTo(UW_LEAVE, NULL, Undef(), 0);
    if (!first) excDiscard(exception);   /* (dropped: its destructor runs and what it owns goes, the unwinding of the destructor that threw goes on afterwards) */
}
#endif
FIRE_FN Value throwValueR(Value exception, bool resumable) {
    Handler* h;
    if (FIRE_UNLIKELY(exception.kind != K_Class)) return kindError("throw on a value of type %s which is not an object.", exception.kind);   /* (the VM's ArgumentException) */
    if (FIRE_UNLIKELY(!leafAlive(exception))) return destroyedError(exception);   /* (a destroyed object: what is thrown is the DestroyedException, like in the VM) */
    if (FIRE_UNLIKELY(!fire_isExceptionObj(asObj(exception)))) {   /* (only an Exception can be thrown, SPEC 7.2: an object of another class - through `any` - is the ArgumentException) */
        char text[300];
        snprintf(text, sizeof text, "throw on an object of class '%s', which is no Exception - only an Exception (or a class derived from it) can be thrown.", className(asObj(exception)->cls));
        return fireError("ArgumentException", text);
    }
    excTravel(asObj(exception));
#ifdef FIRE_VM
    fire_vmTraceThrow(asObj(exception));   /* (the stack of its first throw, docs/spec/STACKTRACE.md) */
#else
    fire_traceThrowHere(asObj(exception));
#endif
#ifdef FIRE_DEBUG
    /* a debugger: an exception that nothing catches stops at the throw, before anything is unwound; `resume` ignores it (the throw gives undefined) */
    if (FIRE_UNLIKELY(g_dbgArmed)) {
        if (!wouldBeCaught(exception)) { if (fire_dbgUnhandled(exception)) return Undef(); }
        else if (g_dbgThrown) fire_dbgThrown(exception);   /* (a catch takes it: the debugger asked for those too) */
    }
#endif
    h = g_handlers;
    if (!h) {   /* nothing catches it: the program ends here (like the VM, without unwinding the stack) */
#ifdef FIRE_THREADS
        if (g_jobDepth > 0) return jobUnhandled(exception);   /* a job of `fire global`: it ends, the exception goes to `catch threads` */
        if (g_isThread) return threadUnhandled(exception);   /* a fire thread ends; the exception goes to the main program */
#endif
        if (g_halting || g_failExit) reportDroppedAtEnd(exception);   /* (while the program is torn down: dropped, Debug says so) */
        else reportUnhandled(exception);
#if defined(FIRE_EXCEPTIONS) && !defined(FIRE_VM) && !defined(FIRE_LIBRARY)
        /* (the generated code can unwind - it checks after its calls: the program ends like with `leave`, with exit code 1; the open scopes and then the globals are
         * destroyed as at the normal end, destructors included, SPEC 7.6. The same when a destructor throws at the normal end of the program, while the globals are
         * destroyed (g_halting): nothing catches it there - it is dropped (reportDroppedAtEnd: Debug says so), the rest is destroyed, the exit code stays; what an
         * exception throws that nothing caught first is reported - what a destructor throws after that is dropped, the other destructors still run) */
        fire_failEnd(exception);
        return Undef();
#endif
        exitNow(1);
    }
    g_handlers = h->prev;
    if (!h->finallyOnly) {
        int found = -1;
        uint32_t i;
        for (i = 0; i < h->info->ncatch && found < 0; i++)
            if (h->info->types[i] < 0 || excMatches(exception, FIRE_HANDLER_TYPE(h->info, i))) found = (int)i;
        if (found >= 0) {
            Pending pending;
            Handler fin;
            Handler* saved;
#ifdef FIRE_TASKS
            if (FIRE_UNLIKELY(g_dedMoved)) fire_dedicateCaught(h);   /* (caught outside an `await dedicated`: back to the pool) */
#endif
#ifdef FIRE_THREADS
            if (FIRE_UNLIKELY(g_tokTop != NULL)) fire_untilCaught(h);   /* (caught outside an `await ... until x`: its frame is left) */
#endif
            pending.prev = g_pending; pending.exception = exception; pending.token = ++g_throwToken; pending.resumable = (uint8_t)(resumable ? 1 : 0); pending.cleared = 0;
            g_pending = &pending;
            if (h->info->hasFinally) {   /* while the catch block runs, an exception that leaves it must still run the finally */
                fin.prev = g_handlers; fin.info = h->info; fin.fn = NULL; fin.ctx = NULL; fin.origin = h->origin; fin.finallyOnly = 1;
                g_handlers = &fin;
            }
            saved = h->prev;
            h->fn(h->ctx, (uint32_t)found, exception);
            if (FIRE_UNLIKELY(g_guard != 0)) fire_guardCaught();   /* (the catch block ended: the limit of the stack, the memory reserve back) */
            g_pending = pending.prev;
            if (h->info->hasFinally && g_handlers == &fin) g_handlers = fin.prev;   /* the catch block was left with its finally still armed */
            if (g_unwind.active && g_unwind.kind == UW_RESUME && g_unwind.token == pending.token) {
                Value v = g_unwind.value;
                clearUnwind();
                h->prev = saved;      /* the resumed code is still inside the try block: its handler is armed again */
                g_handlers = h;
#ifdef FIRE_DEBUG
                if (FIRE_UNLIKELY(g_dbgArmed) && g_dbgTop) fire_dbgRet(g_dbgTop);   /* back at the throw site (like the VM after resume) */
#endif
                return v;
            }
            if (!g_unwind.active) fatal("internal error: a catch block ended without leaving.");
            return Undef();
        }
    }
    /* no catch clause here: unwind to the function of this handler, which rethrows (after its finally) */
    unwindTo(UW_RETHROW, h, exception, 0);
    return Undef();
}
FIRE_FN Value fire_throwValue1(Value exception) { return throwValueR(exception, true); }
#define throwValue(...) FIRE_EXPAND(FIRE_PICK2(__VA_ARGS__, throwValueR, fire_throwValue1, 0)(__VA_ARGS__))

FIRE_FN void transferTree(Value v, OwnList* const* lists, int n);
/* `e.resume(value)`: continue at the throw that `e` belongs to, which then evaluates to `value`. The value goes to the throw like the value of a `return`
 * (SPEC 2.1): what belongs to the scopes of the function that calls resume that are left now - `lists`: the scopes of the catch block, or all of the function's -
 * does not die with them (it becomes the result of the `throw` expression, which adopts it); what belongs to an outer scope stays there. */
FIRE_FN void resumeThrowIn(Value exception, Value value, OwnList* const* lists, int n) {
    Pending* p;
    for (p = g_pending; p; p = p->prev)
        if (!p->cleared && sameRef(p->exception, exception)) {
            if (!p->resumable) fatal("resume() across a finally block or a rethrow is not supported by the native backend.");
            p->cleared = 1;
            if (n > 0) transferTree(value, lists, n);
            retain(value);
            g_unwind.active = 1; g_unwind.kind = UW_RESUME; g_unwind.target = NULL; g_unwind.value = value; g_unwind.token = p->token;
            return;
        }
    /* (the VM's catchable ArgumentException; the generated code goes to the unwinding exit after the call when the flag is set) */
    fireError("ArgumentException", "resume() was called, but this exception is not being handled right now (either it was already resumed, or there is no active catch for it).");
}
FIRE_FN void resumeThrow(Value exception, Value value) { resumeThrowIn(exception, value, NULL, 0); }
/* In the unwinding of a catch block that ends with the resume of its own throw (not one that is left by another exception, or by the resume of another
 * throw): the scope of the catch block ends now - the handler is over - and not after the scopes of the throw site (SPEC 2.3). */
FIRE_FN bool resumeHere(void) {
    return g_unwind.active && g_unwind.kind == UW_RESUME && g_pending && g_unwind.token == g_pending->token;
}

/* The end of a catch block that did not resume: the throw site is given up. */
FIRE_FN void clearPending(Value exception) {
    Pending* p;
    for (p = g_pending; p; p = p->prev)
        if (!p->cleared && sameRef(p->exception, exception)) { p->cleared = 1; return; }
}

/* ---- Callbacks of natives (SPEC 8.1.4): a lambda that a native of a package calls (`callLam` in the C of a package is this function - CppGenerator
 * PackageNativeText - and the windows' event handlers). An exception that leaves the lambda does not run the catch blocks around the native while the native
 * is still running: it is caught at the lambda (a catch for every exception) and kept in g_unwind as UW_DEFER. The native sees g_unwind.active, its further
 * callbacks do nothing, it cleans up and returns as usual; then the call site of the native throws it (fire_cbRethrow, generated after every call of a native of a
 * package) - the same object, as the VM does. Where nobody waits for the callback (a host service at a safe point, a handler that went on after a wait), the
 * exception is reported (fire_cbReport) and the program goes on. In a package library for the VM the host runs the lambda and keeps its exception
 * (fire_pkg_wrapper.h: call_lambda gives 2); here only the guard. */
#ifdef FIRE_EXCEPTIONS
typedef struct CbCatch { Handler h; Value exc; uint8_t caught; } CbCatch;
static const int32_t fire_cbCatchTypes[1] = { -1 };
static const HandlerInfo fire_cbCatchInfo = { 1, fire_cbCatchTypes, 0, NULL };
FIRE_FN void fire_cbCatch(void* ctx, uint32_t index, Value exception) {
    CbCatch* c = (CbCatch*)ctx;
    (void)index;
    c->exc = exception;
    c->caught = 1;
    clearPending(exception);
    exitJump(&c->h, 0);
}
#endif
/* The exception of a callback is kept for the caller of the native. */
FIRE_FN void fire_cbDefer(Value exception) {
    g_unwind.active = 1; g_unwind.kind = UW_DEFER; g_unwind.target = NULL; g_unwind.value = exception; g_unwind.label = 0;
}
/* The lambda of a callback; during a native (g_traceNat, set at its call site) with the frame of the native below it - `at __GRPHWinTick (native)`
 * (docs/spec/STACKTRACE.md section 4). (The VM in C pushes its own: vm_pkg.c vmPkgRunLambda.) */
FIRE_FN Value fire_cbLam(Value lam, int argc, const Value* args, OwnList* list) {
#ifndef FIRE_VM
    const FireFnInfo* nat = g_traceNat;
#endif
    if (FIRE_UNLIKELY(lamTargetGone(lam))) return Undef();   /* (its `on` target is destroyed: skipped, SPEC 4.2) */
#ifndef FIRE_VM
    if (FIRE_UNLIKELY(nat != NULL) && g_traceTop != NULL) {
        FireTFrame nf;
        Value r;
        nf.line = 0;
        FIRE_TF_ENTER(nf, nat);
        g_traceNat = NULL;   /* (a callback of the lambda's own code is no callback of this native) */
        r = callLam(lam, argc, args, list);
        g_traceNat = nat;
        g_traceTop = nf.prev;
        return r;
    }
#endif
    return callLam(lam, argc, args, list);
}
FIRE_FN Value fire_cbCall(Value lam, int argc, const Value* args, OwnList* list) {
#ifdef FIRE_EXCEPTIONS
    CbCatch c;
    Value r;
#endif
    if (g_unwind.active) return Undef();   /* (an earlier callback of this native threw, or the program is leaving: no more callbacks) */
#ifdef FIRE_EXCEPTIONS
    c.caught = 0;
    c.exc = Undef();
    c.h.info = &fire_cbCatchInfo;
    c.h.fn = fire_cbCatch;
    c.h.ctx = &c;
    pushHandler(&c.h);
    r = fire_cbLam(lam, argc, args, list);
    if (g_handlers == &c.h) popHandler();
    if (c.caught) {
        if (g_unwind.active && g_unwind.kind == UW_JUMP && g_unwind.target == &c.h) clearUnwind();
        if (!g_unwind.active) fire_cbDefer(c.exc);
        return Undef();
    }
    return r;
#else
    return fire_cbLam(lam, argc, args, list);
#endif
}
/* At the call site of a native (generated, when g_unwind.active after it): the exception of its callback is thrown here. */
FIRE_FN void fire_cbRethrow(void) {
    if (g_unwind.active && g_unwind.kind == UW_DEFER) {
        Value x = g_unwind.value;
        clearUnwind();
        throwValueR(x, false);
    }
}
/* Where nobody waits for the callback: the exception is reported, the program goes on. */
FIRE_FN void fire_cbReport(void) {
    if (g_unwind.active && g_unwind.kind == UW_DEFER) {
        Value x = g_unwind.value;
        clearUnwind();
#if defined(FIRE_EXCEPTIONS) && !defined(FIRE_LIBRARY)
        if (x.kind == K_Class) { reportUnhandledIn(x, "(unhandled exception in the callback: ", ")"); excDiscard(x); }   /* (reported: gone) */
#else
        (void)x;
#endif
    }
}

/* Run-time errors the language reports as exceptions (index out of range). */
FIRE_FN Value indexError(const char* what, int64_t index, int64_t length) {
    char text[120];
    int n = snprintf(text, sizeof text, "%s %lld out of range (length %lld).", what, (long long)index, (long long)length);
#ifdef FIRE_EXCEPTIONS
    OwnList unused;
    Str* msg;
    ownListInit(&unused, 0, NULL);
    msg = allocStr((uint32_t)n, &unused);
    widenAscii(text, (uint32_t)n, strChars(msg));
    return throwValue(makeIndexError(StrV(msg), index, length));
#elif defined(FIRE_LIBRARY)
    (void)n;
    return fireError("IndexOutOfBoundsException", text);   /* the VM throws it as the exception of the program */
#else
    (void)n;
    fatalException("IndexOutOfBoundsException", text);
    FIRE_NOT_REACHED(Undef())
#endif
}

#ifdef FIRE_EXCEPTIONS
FIRE_FN void unitConflictThrow(uint32_t from, uint32_t to) {
    char text[240];
    OwnList unused;
    fire_char16 buffer[240];
    Value msg, expected, actual;
    snprintf(text, sizeof text, "Incompatible units: '%s' cannot be converted to '%s'.", g_ud[from].name, g_ud[to].name);
    ownListInit(&unused, 0, NULL);
    msg = newStrFrom(buffer, utf8ToUtf16(text, buffer, 240), &unused);
    expected = newStrFrom(buffer, utf8ToUtf16(g_ud[to].name, buffer, 100), &unused);
    actual = newStrFrom(buffer, utf8ToUtf16(g_ud[from].name, buffer, 100), &unused);
    throwValue(makeUnitError(msg, expected, actual));
}
#endif

FIRE_FN void unitMismatch(Value v, Value expectedText) {
#ifdef FIRE_EXCEPTIONS
    uint32_t actualUnit = (v.kind == K_Int || v.kind == K_Float || v.kind == K_Undefined) ? v.unit : 0;
    fire_char16 actualText[96];
    uint32_t an = actualUnit ? utf8ToUtf16(g_ud[actualUnit].name, actualText, 80) : 0, n;
    const Str* expected = strOf(expectedText);
    OwnList unused;
    Str* msg;
    fire_char16* d;
    Value actual;
    if (!actualUnit) an = widenAscii("(no unit)", 9, actualText);
    ownListInit(&unused, 0, NULL);
    msg = allocStr(15 + expected->length + 7 + an + 1, &unused);
    d = strChars(msg);
    n = widenAscii("Expected unit '", 15, d);
    memcpy(d + n, expected->data, expected->length * sizeof(fire_char16)); n += expected->length;
    n += widenAscii("', got: ", 8, d + n);
    memcpy(d + n, actualText, an * sizeof(fire_char16)); n += an;
    d[n++] = (fire_char16)'.';
    msg->length = n;
    actual = newStrFrom(actualText, an, &unused);
    throwValue(makeUnitError(StrV(msg), expectedText, actual));
#else
    char expected[120], text[300];
    uint32_t actualUnit = (v.kind == K_Int || v.kind == K_Float || v.kind == K_Undefined) ? v.unit : 0;
    strToUtf8(expectedText, expected, sizeof expected);
    snprintf(text, sizeof text, "Expected unit '%s', got: %s.", expected, actualUnit ? g_ud[actualUnit].name : "(no unit)");
    fatalException("UnitMismatchException", text);
#endif
}

#ifndef FIRE_LIBRARY
#ifdef FIRE_EXCEPTIONS
/* Generated: the exception object of the class `cls` (a class that natives of packages throw: `exceptions` of the package) with the message, or an undefined
 * value. */
FIRE_HOST_EXTERN Value makeClassError(const char* cls, Value message);
#endif
/* An exception of the program that a native of a package throws (`fireError("TimeException", "text")`): thrown, or - when the program has no exceptions - the
 * end of the program. */
FIRE_FN Value fireError(const char* cls, const char* utf8) {
#ifdef FIRE_EXCEPTIONS
    OwnList unused;
    fire_char16 text[400];
    Value msg, exception;
    ownListInit(&unused, 0, NULL);
    msg = newStrFrom(text, utf8ToUtf16(utf8, text, 400), &unused);
    exception = makeClassError(cls, msg);
    if (exception.kind == K_Class) return throwValue(exception);
#endif
    fatalException(cls, utf8);
    FIRE_NOT_REACHED(Undef())
}
#endif

/* The kind of a value as the VM names it (in the texts of the errors of calls and fields). */
FIRE_FN const char* valueKindText(Value v) { return kindName(v); }

/* A method that the value does not have (a class that has it with other numbers of arguments is reported by the dispatcher itself): a MissingMemberException. */
FIRE_COLD FIRE_FN Value missingMethod(Value self, const char* name, int argc) {
    char text[400];
    if (self.kind == K_Class && !leafAlive(self)) return destroyedError(self);   /* (the VM looks at a destroyed object first) */
    if (self.kind == K_Class) snprintf(text, sizeof text, "Method '%s' not found on '%s'.", name, className(asObj(self)->cls));
    else snprintf(text, sizeof text, "'%s' (%d argument(s)) is not a known built-in method on a value of type %s.", name, argc, valueKindText(self));
    return fireError("MissingMemberException", text);
}

/* A field that the value does not have: a MissingMemberException (the texts of the VM). */
FIRE_COLD FIRE_FN Value missingField(Value v, const char* name) {
    char text[400];
    if (v.kind == K_Class && !leafAlive(v)) return destroyedError(v);   /* (the VM looks at a destroyed object first) */
    if (v.kind == K_Class) snprintf(text, sizeof text, "Field '%s' does not exist on an instance of '%s' (and there is no 'get_%s' property either).", name, className(asObj(v)->cls), name);
    else if (v.kind == K_String) snprintf(text, sizeof text, "Strings have no field '%s' (only 'Length' and 'Count').", name);
    else if (v.kind == K_Array) snprintf(text, sizeof text, "Arrays have no field '%s' (only 'Length' and 'Count').", name);
    else {
        /* (not an object at all: an ArgumentException, like the VM) */
        if (v.kind == K_Buffer) snprintf(text, sizeof text, "Byte buffers have no field '%s' (only 'Length', 'Count', 'littleEndian').", name);
        else snprintf(text, sizeof text, "Field access on a value of type %s which is not an object.", valueKindText(v));
        return fireError("ArgumentException", text);
    }
    return fireError("MissingMemberException", text);
}

/* An assignment to a field of something that is not an object: an ArgumentException (the text of the VM). */
FIRE_COLD FIRE_FN void notObjectAssign(Value v) {
    char text[200];
    snprintf(text, sizeof text, "Field assignment on a value of type %s which is not an object.", valueKindText(v));
    fireError("ArgumentException", text);
}
/* An assignment to a field the class does not declare (through `any`: classes have fixed fields) and that is no property: the MissingMemberException of
 * the VM (SetField), like reading it. */
FIRE_COLD FIRE_FN void missingFieldSet(Value v, const char* name) {
    char text[400];
    if (v.kind != K_Class) { notObjectAssign(v); return; }
    if (!leafAlive(v)) { destroyedError(v); return; }
    snprintf(text, sizeof text, "Field '%s' does not exist on an instance of '%s' (and there is no 'set_%s' property either).", name, className(asObj(v)->cls), name);
    fireError("MissingMemberException", text);
}
/* An assignment to a property that only has `get`: the VM's ArgumentException. */
FIRE_COLD FIRE_FN void noSetterError(Value v, const char* name) {
    char text[400];
    snprintf(text, sizeof text, "Property '%s' on '%s' has no setter (only 'get').", name, className(asObj(v)->cls));
    fireError("ArgumentException", text);
}

#ifdef FIRE_REFLECTION
/* A reflection call that cannot be done: a ReflectionException, or the end of the program when there are no exceptions. */
FIRE_FN Value rfFail(const char* utf8) {
#ifdef FIRE_EXCEPTIONS
    OwnList unused;
    Value msg;
    ownListInit(&unused, 0, NULL);
    msg = strFromUtf8(utf8, &unused);
    return throwValue(makeReflectError(msg));
#else
    fatalException("ReflectionException", utf8);
#endif
}
#endif

#ifdef FIRE_REFLECTION
/* ---- probes (SPEC 8.14): handlers for writes to the members of an object. An object with probes has flag 2; its setters look at them. ------- */
typedef void (*ProbeRawSet)(Value obj, Value value, OwnList* list, uint32_t caller);
typedef Value (*ProbeRawGet)(Value obj, OwnList* list);
/* A probe; on a computed property (a getter without a setter) `deps` (null-terminated) are the members its getter reads, `getter` evaluates it again and
 * `last` is its value when it was last evaluated. */
typedef struct ProbeEntry { int64_t id; char* member; bool changing; Value handler; const char* const* deps; ProbeRawGet getter; Value last; } ProbeEntry;
typedef struct ProbeNode {
    Obj* obj;
    ProbeEntry* entries; uint32_t n, cap;
    const char* running[8]; uint32_t nrunning;
    struct ProbeNode* next;
} ProbeNode;
extern FIRE_RT_DATA ProbeNode* g_probeNodes;
extern FIRE_RT_DATA int64_t g_probeNextId;

FIRE_FN ProbeNode* probeNodeOf(Obj* o, bool create) {
    ProbeNode* p;
    for (p = g_probeNodes; p; p = p->next) if (p->obj == o) return p;
    if (!create) return NULL;
    p = (ProbeNode*)fire_calloc(1, sizeof(ProbeNode));
    if (!p) allocFailed();
    p->obj = o;
    p->next = g_probeNodes;
    g_probeNodes = p;
    o->h.flags |= 2;
    return p;
}
FIRE_FN void probeRemoveAt(ProbeNode* node, uint32_t i) {
    uint32_t k;
    release(node->entries[i].handler);
    release(node->entries[i].last);
    free(node->entries[i].member);
    for (k = i + 1; k < node->n; k++) node->entries[k - 1] = node->entries[k];
    node->n--;
}
FIRE_FN void probeFree(Obj* o) {
    ProbeNode** at;
    for (at = &g_probeNodes; *at; at = &(*at)->next)
        if ((*at)->obj == o) {
            ProbeNode* p = *at;
            *at = p->next;
            while (p->n) probeRemoveAt(p, p->n - 1);
            free(p->entries);
            free(p);
            return;
        }
}
/* A probe on `member` (null: every member); `deps`, `getter` and `last` only for a computed property (else null, null, Undef()). */
FIRE_FN int64_t probeAddEntryFull(Obj* o, const char* member, bool changing, Value handler, const char* const* deps, ProbeRawGet getter, Value last) {
    ProbeNode* node = probeNodeOf(o, true);
    ProbeEntry* e;
    if (node->n == node->cap) {
        node->cap = node->cap ? node->cap * 2 : 4;
        node->entries = (ProbeEntry*)fire_realloc(node->entries, node->cap * sizeof(ProbeEntry));
        if (!node->entries) allocFailed();
    }
    e = &node->entries[node->n++];
    e->id = g_probeNextId++;
    e->member = NULL;
    if (member) { size_t l = strlen(member); e->member = (char*)fire_malloc(l + 1); if (!e->member) allocFailed(); memcpy(e->member, member, l + 1); }
    e->changing = changing;
    e->handler = lamKeep(handler);
    retain(handler);
    e->deps = deps;
    e->getter = getter;
    e->last = last;
    retain(last);
    return e->id;
}
FIRE_FN int64_t probeAddEntry(Obj* o, const char* member, bool changing, Value handler) { return probeAddEntryFull(o, member, changing, handler, NULL, NULL, Undef()); }
/* `silence obj.member` (member null: all probes of the object). */
FIRE_FN void probeSilence(Obj* o, const char* member) {
    ProbeNode* node = probeNodeOf(o, false);
    uint32_t i;
    if (!node) return;
    for (i = node->n; i-- > 0;)
        if (!member || (node->entries[i].member && strcmp(node->entries[i].member, member) == 0)) probeRemoveAt(node, i);
}
/* `silence <handle>`: that probe only (a handle that is gone is no error). */
FIRE_FN void probeSilenceHandle(int64_t id) {
    ProbeNode* p;
    uint32_t i;
    for (p = g_probeNodes; p; p = p->next)
        for (i = 0; i < p->n; i++) if (p->entries[i].id == id) { probeRemoveAt(p, i); return; }
}

/* The handler gets (new), (old, new), (object, old, new) or (object, name, old, new) by its number of parameters. */
FIRE_FN Value probeRun(const ProbeEntry* e, Value obj, const char* name, Value oldValue, Value newValue, OwnList* list) {
    Value handler = e->handler;
    uint32_t np = lamOf(handler)->nparams;
    Value args[4];
    Value r;
    int argc;
    if (np == 0) argc = 0;
    else if (np == 1) { args[0] = newValue; argc = 1; }
    else if (np == 2) { args[0] = oldValue; args[1] = newValue; argc = 2; }
    else if (np == 3) { args[0] = obj; args[1] = oldValue; args[2] = newValue; argc = 3; }
    else { args[0] = obj; args[1] = strFromUtf8(name, list); args[2] = oldValue; args[3] = newValue; argc = 4; }
    if (FIRE_UNLIKELY(lamTargetGone(handler))) return Undef();   /* (its `on` target is destroyed: skipped - a `changing` handler then cancels nothing; SPEC 4.2) */
    retain(handler);   /* a handler that silences itself must stay alive until it returns */
    r = callLam(handler, argc, args, list);
    release(handler);
    adopt(r, list);
    return r;
}

FIRE_FN void fire_probeDone(ProbeNode* node, const char* name) {
    uint32_t i;
    for (i = 0; i < node->nrunning; i++) if (node->running[i] == name) { node->running[i] = node->running[--node->nrunning]; break; }
}

/* `obj.member = value` on an object with probes: the `changing` handlers (one that returns `false` cancels the write), then the write, then - when the value
 * changed - the `changed` handlers. A handler that writes the same member does not fire it again. */
FIRE_FN void probedSet(Value obj, const char* name, Value value, ProbeRawSet raw, ProbeRawGet get, uint32_t caller) {
    Obj* o = asObj(obj);
    ProbeNode* node = probeNodeOf(o, false);
    OwnList local;
    bool nested = false, cancelled = false;
    Value oldValue;
    uint32_t i;
    ownListInit(&local, poolMark(), NULL);
    if (node) for (i = 0; i < node->nrunning; i++) if (strcmp(node->running[i], name) == 0) nested = true;
#ifdef FIRE_MODULES
#define FIRE_PROBE_RAW() (raw ? raw(obj, value, &local, caller) : fireProbeRawSet(obj, name, value, &local, caller))
#else
#define FIRE_PROBE_RAW() raw(obj, value, &local, caller)
#endif
    if (!node || nested || node->nrunning >= 8) { FIRE_PROBE_RAW(); leave(&local); return; }
    node->running[node->nrunning++] = name;
#ifdef FIRE_MODULES
    oldValue = get ? get(obj, &local) : fireProbeRawGet(obj, name, &local, caller);
#else
    oldValue = get(obj, &local);
#endif
    retain(oldValue);   /* (the assignment below may drop the last reference of the old value: the probes still compare with it and get it) */
    for (i = 0; i < node->n && !g_unwind.active; i++) {
        ProbeEntry e = node->entries[i];
        Value verdict;
        if (!e.changing || (e.member && strcmp(e.member, name) != 0)) continue;
        verdict = probeRun(&e, obj, name, oldValue, value, &local);
        if (g_unwind.active) break;
        if (verdict.kind == K_Bool && !verdict.i) { cancelled = true; break; }
    }
    if (!g_unwind.active && !cancelled) {
        FIRE_PROBE_RAW();
        if (!g_unwind.active && !eq(oldValue, value))
            for (i = 0; i < node->n && !g_unwind.active; i++) {
                ProbeEntry e = node->entries[i];
                if (e.changing || (e.member && strcmp(e.member, name) != 0)) continue;
                probeRun(&e, obj, name, oldValue, value, &local);
            }
        /* the probes on computed properties that read this member: their getter again, `changed` when the value is another */
        for (i = 0; i < node->n && !g_unwind.active; i++) {
            ProbeEntry e = node->entries[i];
            bool depends = false, running = false;
            const char* const* d;
            uint32_t k;
            Value now;
            if (e.deps) for (d = e.deps; *d; d++) if (strcmp(*d, name) == 0) { depends = true; break; }
            if (!depends) continue;
            for (k = 0; k < node->nrunning; k++) if (strcmp(node->running[k], e.member) == 0) running = true;
            if (running || node->nrunning >= 8) continue;
            node->running[node->nrunning++] = e.member;
            now = e.getter(obj, &local);
            if (!g_unwind.active && !eq(e.last, now)) {
                Value old = e.last;
                retain(now);
                node->entries[i].last = now;   /* (before the handler: it may add probes and move the entries) */
                probeRun(&e, obj, e.member, old, now, &local);
                release(old);
            }
            fire_probeDone(node, e.member);
        }
    }
    fire_probeDone(node, name);
    release(oldValue);
    leave(&local);
#undef FIRE_PROBE_RAW
}
#endif

/* A message of the runtime as a string value of the exceptions (owned by the temporary pool). */
FIRE_FN Value fire_asciiMessage(const char* text) {
    OwnList unused;
    uint32_t n = (uint32_t)strlen(text);
    Str* msg;
    ownListInit(&unused, 0, NULL);
    msg = allocStr(n, &unused);
    widenAscii(text, n, strChars(msg));
    return StrV(msg);
}

/* Generated: builds an AccessDeniedException (message) owned by the global scope. */
FIRE_HOST_EXTERN Value makeAccessError(Value message);

/* A private or protected member used from where it may not be (SPEC 5.7): an AccessDeniedException, or the end of the program when there are no exceptions. */
FIRE_FN Value accessDenied(const char* text) {
#ifdef FIRE_EXCEPTIONS
    return throwValue(makeAccessError(fire_asciiMessage(text)));
#else
    fatalException("AccessDeniedException", text);
#endif
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Time in the runtime: ticks of 100 ns like in the VM; used by `Sleep` and the other time bridge functions, by the waiting functions of the devices and by
 * `#timeout`.
 * --------------------------------------------------------------------------------------------------------------------- */
#define TICKS_PER_MS ((int64_t)10000)

/* The `Ticks` of a TimeSpan or a DateTime (only these two classes of the package `time`, found by their names - the descriptor of the class holds the slot;
 * a class of a program that merely has a field `Ticks` is none); false for another object (and for every object when the program has none). */
FIRE_RT_FN bool timeObjTicks(Value v, int64_t* ticks);

/* Is the unit a unit of time (the dimension `s` and nothing else)? `factor` is then its size in seconds. */
FIRE_FN bool unitOfTime(uint32_t u, double* factor) {
    int s = -1, i;
    for (i = 0; i < FIRE_NDIMS; i++) if (strcmp(g_dimNames[i], "s") == 0) s = i;
    if (s < 0 || g_ud[u].dims[s] != 1) return false;
    for (i = 0; i < FIRE_NDIMS; i++) if (i != s && g_ud[u].dims[i] != 0) return false;
    *factor = g_ud[u].scale;
    return true;
}

/* A time as ticks, the way the waiting functions take it: a TimeSpan, a number with a unit of time (`500ms`), or a number (milliseconds). False for anything
 * else. */
FIRE_FN bool timeTicksOf(Value a, int64_t* ticks) {
    double number, perSecond;
    if (a.kind == K_Class) return timeObjTicks(a, ticks);
    if (a.kind != K_Int && a.kind != K_Float) return false;
    number = a.kind == K_Int ? (double)a.i : (double)a.f;
    if (unitIsUnitless(a.unit)) { *ticks = (int64_t)nearbyint(number * (double)TICKS_PER_MS); return true; }
    if (!unitOfTime(a.unit, &perSecond)) return false;
    *ticks = (int64_t)nearbyint(number * perSecond * 1e7);
    return true;
}

/* How long a waiting function waits without a time of its own: `#timeout`, else 30 seconds. */
extern FIRE_RT_DATA int64_t g_defaultTimeoutTicks;

/* The waits of the main program serve the windows of its thread (ROADMAP_TASKS 5b, the wait of the system): `pump` reads what the system has for those
 * windows into their queues (no fire code runs - the program takes the events at its next Pump/Tick - but the windows answer the system meanwhile: they
 * repaint, they answer pings), `wait` waits up to `ms` for the system's next event or for `wake`, which any thread calls when something changed that a
 * waiting main program looks for. The windows package registers them when the first window opens on the main program's thread; without `wait`/`wake`
 * the runtime waits its own way. */
#define FIRE_RT_IDLE_HOOKS 1
extern FIRE_RT_DATA void (*g_idlePump)(void);
extern FIRE_RT_DATA void (*g_idleWait)(int64_t ms);
extern FIRE_RT_DATA void (*g_idleWake)(void);
extern FIRE_RT_DATA fire_atomic32 g_idleOn;   /* (set once, after the three: who reads it sees them) */
extern FIRE_RT_DATA fire_atomic32 g_idleWaiting;   /* (the main program is in `wait` - set before it looks at the count of the events) */
FIRE_FN void fire_setIdleHooks(void (*pump)(void), void (*wait)(int64_t ms), void (*wake)(void)) {
    if (pump == NULL || fire_atomic_load(&g_idleOn)) return;
    g_idlePump = pump;
    g_idleWait = wake != NULL ? wait : NULL;
    g_idleWake = wait != NULL ? wake : NULL;
    fire_atomic_store(&g_idleOn, 1);
}
/* (from any thread, after the change: a main program in the system's wait looks again) */
FIRE_FN void fire_idleWake(void) { if (fire_atomic_load(&g_idleOn) && fire_atomic_load(&g_idleWaiting) && g_idleWake != NULL) g_idleWake(); }
/* (the main program: is this thread the one whose windows the hooks serve) */
#ifdef FIRE_THREADS
FIRE_FN bool fire_isMainProgram(void);
FIRE_FN void sleepTicks(int64_t ticks);
#else
FIRE_FN bool fire_isMainProgram(void) { return true; }
FIRE_FN void sleepTicks(int64_t ticks) {
    int64_t ms, deadline, now;
    if (ticks <= 0) return;
    ms = (ticks + TICKS_PER_MS - 1) / TICKS_PER_MS;
    if (!fire_atomic_load(&g_idleOn)) { fire_plat_sleepMs(ms); return; }
    /* (windows on this thread: they are served while it sleeps) */
    deadline = fire_plat_nowMs() + ms;
    for (;;) {
        g_idlePump();
        now = fire_plat_nowMs();
        if (now >= deadline) return;
        if (g_idleWait != NULL) g_idleWait(deadline - now < 50 ? deadline - now : 50);
        else fire_plat_sleepMs(deadline - now < 5 ? deadline - now : 5);
    }
}
#endif
/* Step 5b - a wait of a native on the main program (the pacing of a window's frames, the wait for a window manager's cycle): with tasks the thread runs
 * tasks meanwhile, like any wait of the main program, until `pred(ctx)` holds or `ms` passed. false: not here (no tasks, not the main program, no strand on
 * this thread) - the native waits its own way. The display backends ask for it with FIRE_RT_HELPING_WAIT (they are built without the runtime too). */
#define FIRE_RT_HELPING_WAIT 1
#ifdef FIRE_THREADS
FIRE_FN bool fire_waitHelping(bool (*pred)(void*), void* ctx, int64_t ms);
FIRE_FN bool fire_frameWait(double seconds);
#else
FIRE_FN bool fire_waitHelping(bool (*pred)(void*), void* ctx, int64_t ms) { (void)pred; (void)ctx; (void)ms; return false; }
FIRE_FN bool fire_frameWait(double seconds) { (void)seconds; return false; }
#endif

/* `#timeout value`: the program has to give a time (the VM fails with an InvalidOperationException; here the program ends). */
FIRE_FN void setDefaultTimeout(Value t) {
    int64_t ticks;
    if (!timeTicksOf(t, &ticks)) fatal("#timeout expects a TimeSpan, a time value or milliseconds.");
    g_defaultTimeoutTicks = ticks;
}

/* ---- the sandbox (docs/spec/SANDBOX.md): the categories of the natives that have effects, the policy a host sets for a run, the exception of a denied call ----
 * A native belongs to one category (or to none); a policy is the set of denied categories. The check on the call path is one test: `g_fireDeny & bit` - the global is 0
 * unless a host set a policy. A category with a limit (`window=N`) stays in the mask while the limit is not used up and the slow path `fireSandboxAllows` counts. */
enum { FIRE_CAP_NONE = 0, FIRE_CAP_FILE_READ, FIRE_CAP_FILE_WRITE, FIRE_CAP_NETWORK, FIRE_CAP_DATABASE, FIRE_CAP_PROCESS, FIRE_CAP_SHELL, FIRE_CAP_LIBRARY, FIRE_CAP_THREAD,
       FIRE_CAP_SLEEP, FIRE_CAP_CONSOLE, FIRE_CAP_CLIPBOARD, FIRE_CAP_WINDOW, FIRE_CAP_DEVICE, FIRE_CAP_AUDIO, FIRE_CAP_AI, FIRE_CAP_UNKNOWN, FIRE_CAP_COUNT };
#define FIRE_CAP_BIT(cap) ((uint32_t)1u << (cap))
extern FIRE_RT_DATA uint32_t g_fireDeny;          /* bit FIRE_CAP_BIT(c): c is denied - or counted (window) */
extern FIRE_RT_DATA int32_t g_fireWindowLimit;    /* the windows the policy allows (-1: no limit), */
extern FIRE_RT_DATA int32_t g_fireWindowCount;    /* and how many were created */
FIRE_FN const char* fireCapName(int cap) {
    static const char* const names[FIRE_CAP_COUNT] = { "none", "file-read", "file-write", "network", "database", "process", "shell", "library", "thread", "sleep", "console",
                                                       "clipboard", "window", "device", "audio", "ai", "unknown" };
    return cap >= 0 && cap < FIRE_CAP_COUNT ? names[cap] : "?";
}
/* the category of a name (n characters of it): 1 .. FIRE_CAP_COUNT - 1, 0 when it is none (also "none" itself) */
FIRE_FN int fireCapByName(const char* name, size_t n) {
    int c;
    for (c = 1; c < FIRE_CAP_COUNT; c++) if (strlen(fireCapName(c)) == n && strncmp(fireCapName(c), name, n) == 0) return c;
    return 0;
}
/* A policy from its text (docs/spec/SANDBOX.md "The policy"): `all`, `none`, `design`, `+category`, `-category`, `window=N`, separated by commas, read from left to right
 * on top of what is set now. false: an item that is none of these (error: its text, errorSize bytes). */
FIRE_FN bool fireSandboxSet(const char* spec, char* error, size_t errorSize) {
    const char* p = spec;
    uint32_t all = 0;
    int c;
    for (c = 1; c < FIRE_CAP_COUNT; c++) all |= FIRE_CAP_BIT(c);
    while (*p) {
        const char* end;
        size_t n;
        while (*p == ' ' || *p == ',' || *p == ';') p++;
        if (!*p) break;
        end = p;
        while (*end && *end != ',' && *end != ';' && *end != ' ') end++;
        n = (size_t)(end - p);
        if (n == 3 && strncmp(p, "all", 3) == 0) { g_fireDeny = all; g_fireWindowLimit = -1; }
        else if (n == 4 && strncmp(p, "none", 4) == 0) { g_fireDeny = 0; g_fireWindowLimit = -1; }
        else if (n == 6 && strncmp(p, "design", 6) == 0) {
            g_fireDeny = all & ~FIRE_CAP_BIT(FIRE_CAP_FILE_READ);
            g_fireWindowLimit = 1;   /* (the preview's own window: the window bit stays set, fireSandboxAllows counts) */
        }
        else if ((*p == '+' || *p == '-') && n > 1 && (c = fireCapByName(p + 1, n - 1)) != 0) {
            if (*p == '+') g_fireDeny &= ~FIRE_CAP_BIT(c); else g_fireDeny |= FIRE_CAP_BIT(c);
            if (c == FIRE_CAP_WINDOW) g_fireWindowLimit = -1;
        }
        else if (n > 7 && strncmp(p, "window=", 7) == 0 && p[7] >= '0' && p[7] <= '9') {
            g_fireWindowLimit = (int32_t)atoi(p + 7);
            g_fireDeny |= FIRE_CAP_BIT(FIRE_CAP_WINDOW);
        }
        else {
            if (error && errorSize) snprintf(error, errorSize, "'%.*s' is no sandbox item (all, none, design, +category, -category, window=N; categories: file-read, file-write, network, database, process, shell, library, thread, sleep, console, clipboard, window, device, audio, ai, unknown)", (int)n, p);
            return false;
        }
        p = end;
    }
    if (g_fireWindowLimit >= 0 && (g_fireDeny & FIRE_CAP_BIT(FIRE_CAP_WINDOW)) == 0) g_fireWindowLimit = -1;
    return true;
}
/* The slow path of the check: the category of a call that the mask names. true: allowed after all (a window that is within the limit - counted). */
FIRE_FN bool fireSandboxAllows(int cap) {
    if (cap == FIRE_CAP_WINDOW && g_fireWindowLimit >= 0 && g_fireWindowCount < g_fireWindowLimit) { g_fireWindowCount++; return true; }
    return false;
}

#ifdef FIRE_VM   /* (the VM enforces the policy; a native build has no check yet: docs/spec/SANDBOX.md "Stand") */
/* The VM: builds a SandboxException (message, capability, native) owned by the global scope. */
FIRE_HOST_EXTERN Value makeSandboxError(Value message, Value capability, Value native);
/* A call the policy denies (docs/spec/SANDBOX.md): the SandboxException that names the category and the native (and what it was about: a path, a host - NULL: nothing);
 * without exceptions in the program the end of it. */
FIRE_FN Value fireSandboxDenyAbout(int cap, const char* native, const char* what) {
    char text[900];
    if (what && *what) snprintf(text, sizeof text, "The sandbox does not allow '%s' (capability '%s') in this run: %.400s", native, fireCapName(cap), what);
    else snprintf(text, sizeof text, "The sandbox does not allow '%s' (capability '%s') in this run.", native, fireCapName(cap));
#ifdef FIRE_EXCEPTIONS
    return throwValue(makeSandboxError(fire_asciiMessage(text), fire_asciiMessage(fireCapName(cap)), fire_asciiMessage(native)));
#else
    fatalException("SandboxException", text);
    FIRE_NOT_REACHED(Undef())
#endif
}
FIRE_FN Value fireSandboxDeny(int cap, const char* native) { return fireSandboxDenyAbout(cap, native, NULL); }
#endif

/* Generated: builds a DestroyedException (message) owned by the global scope. */
FIRE_HOST_EXTERN Value makeDestroyedError(Value message);

/* Generated: builds a DivideByZeroException (message) owned by the global scope. */
FIRE_HOST_EXTERN Value makeDivideError(Value message);

FIRE_FN Value divideByZero(void) {
#ifdef FIRE_EXCEPTIONS
    return throwValue(makeDivideError(fire_asciiMessage("Division by zero.")));
#elif defined(FIRE_LIBRARY)
    return fireError("DivideByZeroException", "Division by zero.");
#else
    fatalException("DivideByZeroException", "Division by zero.");
    FIRE_NOT_REACHED(Undef())
#endif
}

/* The text of the DestroyedException for a reference from before a `fire handover` (the value lives on in the thread), else `text`. */
FIRE_COLD FIRE_FN const char* handedOverText(Value leaf, const char* text) {
    if (!handedOverRef(leaf)) return text;
    return leaf.kind == K_Buffer ? "Access to a buffer that was handed over to a thread ('fire handover')."
         : leaf.kind == K_Class ? "Access to an object that was handed over to a thread ('fire handover')."
         : "Access to an array that was handed over to a thread ('fire handover').";
}
FIRE_FN Value destroyedError(Value leaf) {
    const char* text = leaf.kind == K_Buffer ? "Access to a destroyed buffer." : leaf.kind == K_Class ? "Access to a destroyed object." : leaf.kind == K_Lambda ? "Access to a destroyed lambda." : "Access to a destroyed array.";
#ifdef FIRE_THREADS
    text = handedOverText(leaf, text);   /* (only a program with threads can hand over: without them destroyedError needs nothing but the kind) */
#endif
#ifdef FIRE_EXCEPTIONS
    return throwValue(makeDestroyedError(fire_asciiMessage(text)));
#else
    fatalException("DestroyedException", text);
    FIRE_NOT_REACHED(Undef())
#endif
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Arrays and byte buffers
 * --------------------------------------------------------------------------------------------------------------------- */

/* `a[i]` for arrays, buffers and strings (objects with a GetIndex method are handled by the generated code). */
/* ---- Typed arrays (SPEC 8.4.2, ArrTyped above; the VM: Values.ArrayElem) ------------------------------------------------------------------ */
FIRE_FN const char* arrElemName(uint8_t e);
/* The element type of a typed array as messages write it: the class of an array of objects, else the number type. */
FIRE_FN bool arrClassFits(const ArrClass* ac, Value v) { return ac->fits(v) && (!ac->targ || objFitsTArgs(v, ac->targ)); }
FIRE_FN const char* arrTypeName(uint8_t e, uint32_t unit, uint8_t flags) { return (flags & TU_CLASS) && g_arrClasses && unit ? g_arrClasses[unit - 1].display : arrElemName(e); }
/* The type of an array as the message of a store that does not fit shows it: the element, with its unit (`float:m`, `int:any`). */
FIRE_FN void arrTypeText(char* out, size_t cap, uint8_t e, uint32_t unit, uint8_t flags) {
    const char* base = arrTypeName(e, unit, flags);
    if (!(flags & TU_CLASS) && (flags & TU_ANY)) snprintf(out, cap, "%s:any", base);
    else if (!(flags & TU_CLASS) && (flags & TU_UNIT) && unit) snprintf(out, cap, "%s:%s%s", base, (flags & TU_DIMONLY) ? "any " : "", unitSuffix(unit));
    else snprintf(out, cap, "%s", base);
}
/* The element type of a typed array as a type argument (`class extends T[]`: the `T` of the extension of arrays, docs/spec/ARRAY_EXTENSIONS.md 4): the
 * class of an array of objects, a number with its width (`int[16]`, `byte`, `float[32]`; feature level 7), NULL where it is not known. */
FIRE_FN bool arrClassIsArray(uint32_t ac);
FIRE_FN const char* fireArrElemTypeArg(const ArrTyped* t) {
    if ((t->flags & TU_CLASS) && g_arrClasses && t->unit) return g_arrClasses[t->unit - 1].display;
    return t->elem >= E_I8 && t->elem <= E_Char ? arrElemName(t->elem) : t->elem == E_U8 ? "byte" : NULL;
}
FIRE_FN const char* arrElemName(uint8_t e) {
    switch (e) {
        case E_I8: return "int[8]"; case E_I16: return "int[16]"; case E_I32: return "int[32]"; case E_I64: return "int";
        case E_F8: return "float[8]"; case E_F16: return "float[16]"; case E_F32: return "float[32]"; case E_F64: return "float";
        case E_Bool: return "bool"; case E_Char: return "char"; case E_U8: return "byte"; default: return "any";
    }
}
FIRE_FN bool arrElemIsFloat(uint8_t e) { return e >= E_F8 && e <= E_F64; }
FIRE_FN int arrElemBits(uint8_t e) { return e == E_I8 || e == E_F8 || e == E_U8 ? 8 : e == E_I16 || e == E_F16 ? 16 : e == E_I32 || e == E_F32 ? 32 : 64; }
/* The bytes of one packed element. */
FIRE_FN size_t arrElemSize(uint8_t e) {
    switch (e) {
        case E_I8: case E_U8: case E_Bool: return 1;
        case E_I16: case E_Char: return 2;
        case E_I32: case E_F8: case E_F16: case E_F32: return 4;
        case E_F64: return sizeof(Real);
        case E_I64: return sizeof(FireInt);   /* (`int`: 4 bytes with #intwidth 32) */
        default: return 8;
    }
}
/* The hints of `undefined` for the float elements: NaNs with a payload nothing computes. */
#define FIRE_UNDEF_F32 0x7FC0F1E5u
#define FIRE_UNDEF_F64 0x7FF8F1E5F1E5F1E5ull
/* A number that has the bits of the hint of `undefined` (it is stored by arrPackedSet, which marks it real): the generated stores into packed arrays ask. */
FIRE_ALWAYS_INLINE FIRE_FN bool fire_f32IsHint(float x) { uint32_t b; memcpy(&b, &x, sizeof b); return b == FIRE_UNDEF_F32; }
FIRE_ALWAYS_INLINE FIRE_FN bool fire_realIsHint(Real x) {
#ifdef FIRE_FLOAT32
    uint32_t b; memcpy(&b, &x, sizeof b); return b == FIRE_UNDEF_F32;
#else
    uint64_t b; memcpy(&b, &x, sizeof b); return b == FIRE_UNDEF_F64;
#endif
}

/* The value as an element of the typed array `t` (VM: ArrayElem.TryConvert): an int cut to the width, a float rounded, an int becomes a float in a float
 * array, a number converted into the unit of the elements; `undefined` fits every type. Anything else is the exception (ArgumentException,
 * UnitMismatchException, OverflowException) - then *ok is false. */
FIRE_COLD FIRE_FN Value arrElemWrong(const ArrTyped* t, Value v, bool* ok) {
    char text[200];
    snprintf(text, sizeof text, "An element of an array of %s must be %s (or undefined), not %s.", arrElemName(t->elem),
             t->elem == E_Bool ? "a bool" : t->elem == E_Char ? "a char" : arrElemIsFloat(t->elem) ? "a number" : "an int", coerceKindName(v.kind));
    fireError("ArgumentException", text);
    *ok = false;
    return Undef();
}
/* An element of an array of a class that is something else (VM: ArrayElem.TryConvert). */
FIRE_COLD FIRE_FN Value arrClassWrong(const ArrTyped* t, Value v, bool* ok) {
    char text[300];
    const char* display = arrTypeName(t->elem, t->unit, t->flags);
    const FireEnum* en = enumOf(v);
    char lam[160];
    if (v.kind == K_Lambda) snprintf(lam, sizeof lam, "a lambda with %u parameter(s)", (unsigned)lamOf(v)->nparams);
    else if (v.kind == K_Array && leafAlive(v) && arrOf(v)->typed) {   /* (an array where an array of arrays wants another one: its type) */
        char tt[120];
        arrTypeText(tt, sizeof tt, arrOf(v)->typed->elem, arrOf(v)->typed->unit, arrOf(v)->typed->flags);
        snprintf(lam, sizeof lam, "%s[]", tt);
    }
    else if (v.kind == K_Array) snprintf(lam, sizeof lam, "an array with other elements");
    snprintf(text, sizeof text, "An element of an array of %s must be %s %s (or undefined), not %s.", display, fire_typeArticle(display), display,
             v.kind == K_Class ? className(asObj(v)->cls) : en ? en->name : v.kind == K_Lambda || v.kind == K_Array ? lam : kindName(v));
    fireError("ArgumentException", text);
    *ok = false;
    return Undef();
}
FIRE_FN Value arrElemConvert(const ArrTyped* t, Value v, bool* ok) {
    bool isFloat;
    *ok = true;
    if (FIRE_UNLIKELY(v.kind == K_Undefined && (t->flags & TU_DEFINED))) {
        char text[200];
        snprintf(text, sizeof text, "An element of a defined array of %s cannot be undefined.", arrTypeName(t->elem, t->unit, t->flags));
        fireError("ArgumentException", text);
        *ok = false;
        return Undef();
    }
    /* (an array of a class, a string or an enum: what fits stays as it is - a destroyed object too, every use of it reports that) */
    if (t->flags & TU_CLASS) {
        if (v.kind == K_Undefined) return v;
        /* (SPEC 2.5: an element of an array of a class is a declaration with a type - a destroyed object is the DestroyedException, like `x is of Dog`; the
         * prelude's containers move what they hold with __array_copy, which does not check) */
        if (FIRE_UNLIKELY(v.kind == K_Class && !leafAlive(v))) { destroyedError(v); *ok = false; return Undef(); }
        if (arrClassFits(&g_arrClasses[t->unit - 1], v)) return v;
        /* (`string names[]`, DECISIONS D14: any other value becomes its text - x.ToString(), a new string of the pool; its exception propagates) */
        if (!strcmp(g_arrClasses[t->unit - 1].display, "string")) {
            v = guardStr(v);
#ifdef FIRE_EXCEPTIONS
            if (g_unwind.active) *ok = false;
#endif
            return v;
        }
        return arrClassWrong(t, v, ok);
    }
    if (t->elem == E_Bool || t->elem == E_Char) {
        if (v.kind == K_Undefined) return Undef();
        if (v.kind == (t->elem == E_Bool ? K_Bool : K_Char)) return v;
    } else {
        isFloat = arrElemIsFloat(t->elem);
        /* (the common case - an int without a unit into an array of ints without one: the width only) */
        if (FIRE_LIKELY(v.kind == K_Int && !isFloat && v.unit == 0 && !(t->flags & (TU_ANY | TU_UNIT)))) { v.reserved = 0; return intToWidth(v, arrElemBits(t->elem), t->elem == E_U8); }
        if (v.kind == K_Int || v.kind == K_Undefined || (isFloat && v.kind == K_Float)) {
            if (t->flags & TU_ANY) {
                /* (`: any`: every unit, kept) */
            } else if (t->flags & TU_UNIT) {
                v = adaptUnit(v, t->unit, (t->flags & TU_DIMONLY) != 0, false, t->unitText);
                if (g_unwind.active) { *ok = false; return Undef(); }
            } else if (v.unit != 0 && !unitIsUnitless(v.unit)) {
                unitMismatch(v, t->unitText);
                *ok = false;
                return Undef();
            }
            if (v.kind == K_Undefined) return v;
            return convertWidth(v, arrElemBits(t->elem), isFloat, t->elem == E_U8);
        }
    }
    return arrElemWrong(t, v, ok);
}

FIRE_FN bool arrIsReal(const ArrTyped* t, uint32_t i) { return t->real && (t->real[i >> 3] >> (i & 7) & 1); }
FIRE_FN void arrSetReal(ArrTyped* t, uint32_t i, uint32_t length, bool real) {
    if (!t->real) {
        if (!real) return;
        t->real = (uint8_t*)fire_calloc((length + 7) / 8, 1);
        if (FIRE_UNLIKELY(!t->real)) allocFailed();
    }
    if (real) t->real[i >> 3] |= (uint8_t)(1u << (i & 7)); else t->real[i >> 3] &= (uint8_t)~(1u << (i & 7));
}

/* The unit of the elements of the packed array `t`, and whether element i of an int64 array is a number (not the mark of `undefined`) - one source for arrPackedAt
 * and its macro. */
#define FIRE_PACKED_UNIT_(t) (((t)->flags & TU_UNIT) ? (t)->unit : 0)
#define FIRE_PACKED_I64_OK_(t, i) (((const FireInt*)(t)->data)[i] != FIRE_INT_UNDEF || arrIsReal((t), (i)))
/* Element i of a packed array of the element `elem` (the generated code gives a constant: the switch folds - see arrPackedGet). */
FIRE_ALWAYS_INLINE FIRE_FN Value arrPackedAt(const Arr* a, uint32_t i, uint8_t elem) {
    const ArrTyped* t = a->typed;
    uint32_t u = FIRE_PACKED_UNIT_(t);
    switch (elem) {
        case E_I8: { int8_t x = ((const int8_t*)t->data)[i]; if (FIRE_LIKELY(x != INT8_MIN) || arrIsReal(t, i)) return Int(x, u); break; }
        case E_I16: { int16_t x = ((const int16_t*)t->data)[i]; if (FIRE_LIKELY(x != INT16_MIN) || arrIsReal(t, i)) return Int(x, u); break; }
        case E_I32: { int32_t x = ((const int32_t*)t->data)[i]; if (FIRE_LIKELY(x != INT32_MIN) || arrIsReal(t, i)) return Int(x, u); break; }
        case E_I64: if (FIRE_LIKELY(FIRE_PACKED_I64_OK_(t, i))) return Int(((const FireInt*)t->data)[i], u); break;
        case E_U8: { uint8_t x = ((const uint8_t*)t->data)[i]; if (FIRE_LIKELY(x != 0xFF) || arrIsReal(t, i)) return Int(x, u); break; }
        case E_F8: case E_F16: case E_F32: {
            float x = ((const float*)t->data)[i];
            uint32_t bits;
            memcpy(&bits, &x, sizeof bits);
            if (FIRE_LIKELY(bits != FIRE_UNDEF_F32) || arrIsReal(t, i)) return Float((Real)x, u);
            break;
        }
        case E_F64: {
            Real x = ((const Real*)t->data)[i];
#ifdef FIRE_FLOAT32
            uint32_t bits; const uint32_t hint = FIRE_UNDEF_F32;
#else
            uint64_t bits; const uint64_t hint = FIRE_UNDEF_F64;
#endif
            memcpy(&bits, &x, sizeof bits);
            if (FIRE_LIKELY(bits != hint) || arrIsReal(t, i)) return Float(x, u);
            break;
        }
        case E_Bool: { uint8_t x = ((const uint8_t*)t->data)[i]; if (FIRE_LIKELY(x != 2)) return Bool(x != 0); break; }
        case E_Char: { uint16_t x = ((const uint16_t*)t->data)[i]; if (FIRE_LIKELY(x != 0xFFFF) || arrIsReal(t, i)) return Char(x); break; }
    }
    return UndefU(u);   /* (`undefined` of an array with a unit carries it, like in the VM: it prints as `undefined:mm`) */
}
#ifdef FIRE_UNOPT_MACROS
/* (TinyCC calls the function - an int64 element is the test of the function in a macro; `a` and `i` count more than once: the generated code gives names and
 * `(uint32_t)<slot>.i`.) */
#define arrPackedAt(a, i, elem) ((elem) == E_I64 && FIRE_PACKED_I64_OK_((a)->typed, (i)) ? Int(((const FireInt*)(a)->typed->data)[i], FIRE_PACKED_UNIT_((a)->typed)) : arrPackedAt((a), (i), (elem)))
#endif
/* Element i of a packed array. */
FIRE_FN Value arrPackedGet(const Arr* a, uint32_t i) { return arrPackedAt(a, i, a->typed->elem); }

/* Element i of a packed array = `v` (converted already, see arrElemConvert). */
FIRE_FN void arrPackedSet(Arr* a, uint32_t i, Value v) {
    ArrTyped* t = a->typed;
    bool undef = v.kind == K_Undefined, hint = false;
    switch (t->elem) {
        case E_I8: { int8_t x = undef ? INT8_MIN : (int8_t)v.i; hint = !undef && x == INT8_MIN; ((int8_t*)t->data)[i] = x; break; }
        case E_I16: { int16_t x = undef ? INT16_MIN : (int16_t)v.i; hint = !undef && x == INT16_MIN; ((int16_t*)t->data)[i] = x; break; }
        case E_I32: { int32_t x = undef ? INT32_MIN : (int32_t)v.i; hint = !undef && x == INT32_MIN; ((int32_t*)t->data)[i] = x; break; }
        case E_I64: { FireInt x = undef ? FIRE_INT_UNDEF : (FireInt)v.i; hint = !undef && x == FIRE_INT_UNDEF; ((FireInt*)t->data)[i] = x; break; }
        case E_U8: { uint8_t x = undef ? 0xFF : (uint8_t)v.i; hint = !undef && x == 0xFF; ((uint8_t*)t->data)[i] = x; break; }
        case E_F8: case E_F16: case E_F32: {
            float x;
            uint32_t bits = FIRE_UNDEF_F32;
            if (undef) memcpy(&x, &bits, sizeof x); else { x = (float)v.f; memcpy(&bits, &x, sizeof bits); hint = bits == FIRE_UNDEF_F32; }
            ((float*)t->data)[i] = x;
            break;
        }
        case E_F64: {
            Real x;
#ifdef FIRE_FLOAT32
            uint32_t bits = FIRE_UNDEF_F32; const uint32_t hintBits = FIRE_UNDEF_F32;
#else
            uint64_t bits = FIRE_UNDEF_F64; const uint64_t hintBits = FIRE_UNDEF_F64;
#endif
            if (undef) memcpy(&x, &bits, sizeof x); else { x = v.f; memcpy(&bits, &x, sizeof bits); hint = bits == hintBits; }
            ((Real*)t->data)[i] = x;
            break;
        }
        case E_Bool: ((uint8_t*)t->data)[i] = undef ? 2 : (v.i ? 1 : 0); return;
        case E_Char: { uint16_t x = undef ? 0xFFFF : (uint16_t)v.i; hint = !undef && x == 0xFFFF; ((uint16_t*)t->data)[i] = x; break; }
    }
    if (hint || t->real) arrSetReal(t, i, a->length, hint);
}

/* The Values of a packed array (a native function asks for them): unpacked once; the type stays (arraySet still converts). */
FIRE_COLD FIRE_FN Value* arrUnpack(Arr* a) {
    ArrTyped* t = a->typed;
    Value* items = (t->own & AT_INLINE) ? (Value*)((char*)a + FIRE_HDR(Arr)) : (Value*)dataAlloc(1, a->length, sizeof(Value));
    uint32_t i;
    if (FIRE_UNLIKELY(!items)) allocFailed();
    for (i = 0; i < a->length; i++) items[i] = arrPackedGet(a, i);
    if (t->own & AT_DATA) dataFree(t->data);
    free(t->real);
    t->real = NULL;
    t->data = items;
    t->packed = 0;
    t->own = (uint8_t)((t->own & ~AT_DATA) | ((t->own & AT_INLINE) ? 0 : AT_DATA));
    return items;
}

/* Element i of an array (in range, alive): a Value of an untyped or unpacked one, else the packed number. */
FIRE_FN Value arrElemGet(Arr* a, uint32_t i) {
    if (FIRE_LIKELY(!a->typed)) return ((Value*)((char*)a + FIRE_HDR(Arr)))[i];
    return a->typed->packed ? arrPackedGet(a, i) : ((Value*)a->typed->data)[i];
}

FIRE_FN ArrTyped* arrTypedNew(uint8_t elem, uint32_t unit, uint8_t flags, Value unitText) {
    ArrTyped* t = (ArrTyped*)fire_calloc(1, sizeof(ArrTyped));
    if (FIRE_UNLIKELY(!t)) allocFailed();
    t->elem = elem; t->unit = unit; t->flags = flags; t->unitText = unitText;
    t->own = AT_SELF;
    return t;
}

/* Makes the untyped array `a` typed: its elements are converted (false: one did not fit, the exception is thrown and `a` stays as it was). An array with a
 * unit demand of its own dimension only (`: any m`) keeps its Values (each keeps its unit); every other one is packed. */
FIRE_FN bool arrMakeDefined(Arr* a);
FIRE_FN bool arrMakeTyped(Arr* a, uint8_t elem, uint32_t unit, uint8_t flags, Value unitText) {
    /* (`defined int a[]`: typed first, then its undefined elements become 0 - arrMakeDefined) */
    if (flags & TU_DEFINED) {
        if (!arrMakeTyped(a, elem, unit, (uint8_t)(flags & ~TU_DEFINED), unitText)) return false;
        return arrMakeDefined(a);
    }
    {
    ArrTyped probe;
    ArrTyped* t;
    Value* items = (Value*)((char*)a + FIRE_HDR(Arr));
    uint32_t i;
    bool ok;
    memset(&probe, 0, sizeof probe);
    probe.elem = elem; probe.unit = unit; probe.flags = flags; probe.unitText = unitText;
    /* (`undefined` without a unit - a new array is full of it - fits every typed array without a unit demand as it is) */
#define FIRE_ARR_PLAIN_UNDEF(x) ((x).kind == K_Undefined && (x).unit == 0 && !(flags & TU_UNIT))
    /* (`string a[]`: an array that becomes one - a literal, an array without an element type - holds strings only; the text of a single value is what a
     * store of one element makes, D14, and what the typed copy converts - DECISIONS Nachtrag 22.12.2026 (5): "die strenge Variante") */
    if ((flags & TU_CLASS) && !strcmp(g_arrClasses[unit - 1].display, "string")) {
        for (i = 0; i < a->length; i++)
            if (items[i].kind != K_String && items[i].kind != K_Undefined) {
                char text[300];
                const FireEnum* en = enumOf(items[i]);
                snprintf(text, sizeof text, "An element of an array of string must be a string (or undefined), not %s - element %u of the array; 'copy!string[] x' converts the elements to their text.",
                    items[i].kind == K_Class && leafAlive(items[i]) ? className(asObj(items[i])->cls) : en ? en->name : kindName(items[i]), (unsigned)i);
                fireError("ArgumentException", text);
                return false;
            }
    } else
        for (i = 0; i < a->length; i++) { if (FIRE_ARR_PLAIN_UNDEF(items[i])) continue; arrElemConvert(&probe, items[i], &ok); if (!ok) return false; }
    t = arrTypedNew(elem, unit, flags, unitText);
    t->own |= AT_INLINE;
    a->typed = t;
    if (flags & (TU_DIMONLY | TU_ANY | TU_CLASS)) {
        for (i = 0; i < a->length; i++) {
            Value nv = arrElemConvert(t, items[i], &ok);   /* (numbers, or objects that stay: nothing to count - but the text of `string a[]`, D14) */
            if (FIRE_UNLIKELY(!ok)) return false;
            if (FIRE_UNLIKELY(nv.kind == K_String && items[i].kind != K_String)) { retain(nv); release(items[i]); }
            items[i] = nv;
        }
        t->data = items;
        return true;
    }
    t->data = dataAlloc(1, a->length, arrElemSize(elem));
    if (FIRE_UNLIKELY(!t->data)) allocFailed();
    t->own |= AT_DATA;
    t->packed = 1;
    for (i = 0; i < a->length; i++) {
        Value v;
        if (FIRE_ARR_PLAIN_UNDEF(items[i])) { arrPackedSet(a, i, items[i]); continue; }
        v = arrElemConvert(t, items[i], &ok);
        release(items[i]);
        arrPackedSet(a, i, v);
    }
#undef FIRE_ARR_PLAIN_UNDEF
    return true;
    }
}

/* The zero of the elements of a typed array: what an element of a defined one starts with (in the unit of the elements). */
FIRE_FN Value arrZero(const ArrTyped* t) {
    uint32_t u = (t->flags & TU_UNIT) ? t->unit : 0;
    if (t->flags & TU_CLASS) return g_arrClasses[t->unit - 1].zero();   /* ("" for strings, an enum's first value, undefined for objects) */
    if (t->elem == E_Bool) return Bool(false);
    if (t->elem == E_Char) return Char(0);
    return arrElemIsFloat(t->elem) ? Float(0, u) : Int(0, u);
}
/* Makes the typed array `a` a defined one (`defined int a[]`, TU_DEFINED): an undefined element becomes the zero of the type (`new int[n]` starts at 0). An
 * array of objects has no zero: one with an undefined element cannot be defined - the ArgumentException, false. */
FIRE_FN bool arrMakeDefined(Arr* a) {
    ArrTyped* t = a->typed;
    uint32_t i;
    if (!t || (t->flags & TU_DEFINED)) return true;
    if ((t->flags & TU_CLASS) && arrZero(t).kind == K_Undefined) {
        Value* items = (Value*)t->data;
        for (i = 0; i < a->length; i++)
            if (items[i].kind == K_Undefined) {
                char text[200];
                snprintf(text, sizeof text, "An element of a defined array of %s cannot be undefined.", arrTypeName(t->elem, t->unit, t->flags));
                fireError("ArgumentException", text);
                return false;
            }
    }
    if (t->packed) {
        Value zero = arrZero(t);
        for (i = 0; i < a->length; i++) if (arrPackedGet(a, i).kind == K_Undefined) arrPackedSet(a, i, zero);
    } else {
        Value zero = arrZero(t);
        Value* items = (Value*)t->data;
        for (i = 0; i < a->length; i++) if (items[i].kind == K_Undefined) items[i] = zero;
    }
    t->flags |= TU_DEFINED;
    return true;
}

/* OpCode.TypeArray: the array `v` (at depth `rank` its inner arrays) goes into a declaration of a typed array. False: the exception was thrown. */
FIRE_COLD FIRE_FN bool typeArrayWrong(Value v, uint8_t elem, uint32_t unit, uint8_t flags) {
    char text[240];
    snprintf(text, sizeof text, "An array of %s is declared here, not %s.", arrTypeName(elem, unit, flags), coerceKindName(v.kind));
    fireError("ArgumentException", text);
    return false;
}
FIRE_FN bool typeArraySlow(Value v, uint8_t elem, int rank, uint32_t unit, uint8_t flags, Value unitText, int depth);
/* (the common case - an array that has this type already, `int b[] = this.buckets` - embedded: one look at its type) */
FIRE_ALWAYS_INLINE FIRE_FN bool typeArray(Value v, uint8_t elem, int rank, uint32_t unit, uint8_t flags, Value unitText, int depth) {
    if (FIRE_LIKELY(rank == 1 && v.kind == K_Array && leafAlive(v) && arrOf(v)->typed && arrOf(v)->typed->elem == elem && arrOf(v)->typed->flags == flags
                    && (!(flags & (TU_UNIT | TU_CLASS)) || arrOf(v)->typed->unit == unit))) return true;
    return typeArraySlow(v, elem, rank, unit, flags, unitText, depth);
}
/* `T items[]`, `new T[n]` (OpCode.TypeArrayOfParam): the array typed by a type argument that types arrays (TArg.arrElem; a class by TArg.arrClass). */
FIRE_FN bool typeArrayOfArg(Value v, const TArg* ta) {
    uint32_t ac = ta->arrClass && ta->arrMap ? ta->arrMap[ta->arrClass] : ta->arrClass;
    if (v.kind != K_Array) return true;   /* (a buffer: `T items[]` of a `Box<byte>` - vmTypeArrayOfParam of the VM) */
    return typeArray(v, (uint8_t)(ta->arrElem - 1), 1, ac, ac ? TU_CLASS : 0, Undef(), 1);
}
FIRE_FN bool typeArraySlow(Value v, uint8_t elem, int rank, uint32_t unit, uint8_t flags, Value unitText, int depth) {
    Arr* a;
    char text[300];
    if (v.kind == K_Undefined) return true;
    /* (a declaration of a typed array holds an array or nothing - like `int x` holds an int) */
    if (v.kind != K_Array) return typeArrayWrong(v, elem, unit, flags);
    if (!leafAlive(v) || depth > 64) return true;
    a = arrOf(v);
    if (depth < rank) {
        uint32_t i;
        Value* items = arrValues(a);
        if (!items) return true;
        for (i = 0; i < a->length; i++) if (!typeArray(items[i], elem, rank, unit, flags, unitText, depth + 1)) return false;
        return true;
    }
    if (elem == 14) {   /* (`any a[]`: an array without an element type, and no other - an `int[]` is no `any[]`) */
        char other[120];
        if (!a->typed) return true;
        arrTypeText(other, sizeof other, a->typed->elem, a->typed->unit, a->typed->flags);
        snprintf(text, sizeof text, "An array of %s cannot be stored where an array of any is declared: an array of 'any' is one without an element type - 'copy!any[] x' makes one of it.", other);
        fireError("ArgumentException", text);
        return false;
    }
    if (a->typed) {
        /* (a defined array goes where one of its elements is declared; a declaration of a defined one makes an array defined) */
        if (a->typed->elem == elem && (a->typed->flags & ~TU_DEFINED) == (flags & ~TU_DEFINED) && (!(flags & (TU_UNIT | TU_CLASS)) || a->typed->unit == unit)) {
            if (flags & TU_DEFINED) return arrMakeDefined(a);
            return true;
        }
        /* (an array of a derived class is no array of its base class or interface: arrays are invariant - TYPING 3.4; a reader takes an IEnumerable) */
        {
        char other[120], wanted[120];
        arrTypeText(other, sizeof other, a->typed->elem, a->typed->unit, a->typed->flags);
        arrTypeText(wanted, sizeof wanted, elem, unit, flags);
        snprintf(text, sizeof text, "An array of %s cannot be stored where an array of %s is declared.", other, wanted);
        }
        fireError("ArgumentException", text);
        return false;
    }
    return arrMakeTyped(a, elem, unit, flags, unitText);
}
/* ---- A defined array and a plain declaration, a plain array and a defined declaration (docs/spec/DEFINED_LITERALS.md, DECISIONS Nachtrag 22.12.2026:
 * "B muss natuerlich bleiben wie es ist ... defined array kopiert implizit in undefined array - umgekehrt nicht"). OpCode.TypeArray with a mode (feature
 * level 5) for an array of rank 1: nothing is converted in place that somebody else may hold.
 *   - a defined array into a plain declaration: a copy (`copy x`, owned by `list`) that is a plain array; TA_KEEP (a parameter of a method that is
 *     proven never to write into the array nor to pass it on): the array itself, still defined;
 *   - a plain array into a defined declaration: the ArgumentException that names the copy;
 *   - an array nobody holds yet (a statement temporary, a result on its way, a fresh argument of the running call) changes in place - nobody can tell;
 *   - TA_LITERAL: an array literal typed by its values right where it was made (`var a = [1, 2]`: a defined int[]) - an element that is undefined after
 *     all (`[trust u]`) is the ArgumentException of a defined array, not a silent 0.
 * Arrays of arrays (rank > 1) and every other case: typeArray as before. Returns the value the declaration holds (of an exception: v). */
enum { TA_KEEP = 2, TA_LITERAL = 4 };
FIRE_FN Value deepCopy(Value v, OwnList* owner);
FIRE_FN bool arrIsLoose(const Owned* o, const OwnList* callOwn) {
    return !o->owner || o->owner->home != NULL || o->owner->mark == 0xFFFFFFFEu /* AL_MARK: an argument list */ || (callOwn != NULL && o->owner == callOwn);
}
FIRE_FN Value typeArrayAt(Value v, uint8_t elem, int rank, uint32_t unit, uint8_t flags, Value unitText, int mode, OwnList* list, const OwnList* callOwn) {
    if (rank == 1 && v.kind == K_Array && leafAlive(v)) {
        Arr* a = arrOf(v);
        ArrTyped* t = a->typed;
        if (t) {
            if (FIRE_LIKELY(t->flags == flags && t->elem == elem && (!(flags & (TU_UNIT | TU_CLASS)) || t->unit == unit))) return v;
            if (t->elem == elem && ((t->flags ^ flags) == TU_DEFINED) && (!(flags & (TU_UNIT | TU_CLASS)) || t->unit == unit)) {
                bool loose = arrIsLoose(&a->h, callOwn);
                if (flags & TU_DEFINED) {
                    char text[440], name[120];
                    if (loose) { arrMakeDefined(a); return v; }
                    arrTypeText(name, sizeof name, elem, unit, (uint8_t)(flags & ~TU_DEFINED));
                    snprintf(text, sizeof text, "An array of %s cannot be stored where a defined array of %s is declared: it would change for everyone who holds it - 'copy x' makes a copy that becomes the defined array.", name, name);
                    fireError("ArgumentException", text);
                    return v;
                }
                if ((mode & TA_KEEP) || list == NULL) return v;
                if (loose) { t->flags = (uint8_t)(t->flags & ~TU_DEFINED); return v; }
                {
                    Value r = deepCopy(v, list);
                    if (r.kind == K_Array && r.p != v.p && arrOf(r)->typed) arrOf(r)->typed->flags = (uint8_t)(arrOf(r)->typed->flags & ~TU_DEFINED);
                    return r;
                }
            }
        } else if ((mode & TA_LITERAL) && (flags & TU_DEFINED)) {
            Value* items = (Value*)((char*)a + FIRE_HDR(Arr));
            uint32_t i;
            for (i = 0; i < a->length; i++)
                if (FIRE_UNLIKELY(items[i].kind == K_Undefined)) {
                    char text[200];
                    snprintf(text, sizeof text, "An element of a defined array of %s cannot be undefined.", arrTypeName(elem, unit, flags));
                    fireError("ArgumentException", text);
                    return v;
                }
        }
    }
    typeArray(v, elem, rank, unit, flags, unitText, 1);
    return v;
}
/* ---- Arrays of arrays (`int[][]`, `Dog[][]`, `byte[][]`; DECISIONS Nachtrag 22.12.2026 (2)): the outer array carries its element type too - an entry of
 * g_arrClasses whose display is the type of its elements, "int[]" (TU_CLASS, like an array of a class); `fits` of such an entry is arrOfFits or arrBufFits. */
FIRE_FN bool arrClassIsArray(uint32_t ac) {
    const char* d;
    size_t n;
    if (!g_arrClasses || !ac) return false;
    d = g_arrClasses[ac - 1].display;
    n = d ? strlen(d) : 0;
    return n > 2 && d[n - 1] == ']' && d[n - 2] == '[';
}
/* an element of an untyped array that would become one of the type of `t`, without an exception (what arrElemConvert takes) */
FIRE_FN bool arrElemFitsQuiet(const ArrTyped* t, Value v) {
    if (v.kind == K_Undefined) return !(t->flags & TU_DEFINED) && (v.unit == 0 || (t->flags & TU_ANY) != 0 || ((t->flags & TU_UNIT) && v.unit == t->unit));
    if (t->flags & TU_CLASS) {
        if (!strcmp(g_arrClasses[t->unit - 1].display, "string")) return true;
        if (v.kind == K_Class && !leafAlive(v)) return false;
        return arrClassFits(&g_arrClasses[t->unit - 1], v);
    }
    if (t->elem == E_Bool) return v.kind == K_Bool;
    if (t->elem == E_Char) return v.kind == K_Char;
    if (!(v.kind == K_Int || (arrElemIsFloat(t->elem) && v.kind == K_Float))) return false;
    if (t->flags & TU_ANY) return true;
    if (t->flags & TU_UNIT) return v.unit == 0 || v.unit == t->unit;
    return v.unit == 0 || unitIsUnitless(v.unit);
}
/* Is `v` an array of this element type - what an element of an array of such arrays is: a typed array of exactly that type (`defined` aside); an array
 * without an element type (a literal) becomes one when every element fits, as a declaration `int a[]` types it. No exception: false. */
FIRE_FN bool arrOfFits(Value v, uint8_t elem, uint32_t unit, uint8_t flags, Value unitText) {
    Arr* a;
    Value* items;
    uint32_t i;
    ArrTyped probe;
    if (v.kind == K_Undefined) return true;
    if (v.kind != K_Array || !leafAlive(v)) return false;
    a = arrOf(v);
    flags = (uint8_t)(flags & ~TU_DEFINED);
    if (a->typed) return a->typed->elem == elem && (a->typed->flags & ~TU_DEFINED) == flags && (!(flags & (TU_UNIT | TU_CLASS)) || a->typed->unit == unit);
    memset(&probe, 0, sizeof probe);
    probe.elem = elem; probe.unit = unit; probe.flags = flags; probe.unitText = unitText;
    items = (Value*)((char*)a + FIRE_HDR(Arr));
    for (i = 0; i < a->length; i++) if (!arrElemFitsQuiet(&probe, items[i])) return false;
    return arrMakeTyped(a, elem, unit, flags, unitText);
}
/* ... a buffer (`byte[][]`, `word[][]`: the inner arrays are buffers) */
FIRE_FN bool arrBufFits(Value v, bool words) {
    if (v.kind == K_Undefined) return true;
    return v.kind == K_Buffer && leafAlive(v) && (words ? bufOf(v)->elem > 1 : bufOf(v)->elem == 1);
}
/* `x!int[]`, `x!Circle[][]` (OpCode.CastTo of a name with "[]", SPEC 6): is `v` an array of `elem` at depth `rank` - nothing is converted. `elem` is
 * int, float, bool, char, string or the name of a class, an interface or an enum (`plain`: its plain name, as g_arrClasses has it; `isOf`: its `is of` test).
 * A typed array fits when its element type is `elem` (any width of int or float; a class exactly that class - arrays are invariant, TYPING 3.4, as an
 * assignment takes them); an untyped one when each element is `undefined` or `is of` the element type (an array of arrays: each one, a level down).
 * `undefined` passes (as every cast). */
FIRE_FN bool arrCastElemIs(Value e, const char* elem, bool (*isOf)(Value)) {
    if (e.kind == K_Undefined) return true;
    if (!strcmp(elem, "int")) return e.kind == K_Int && e.reserved == 0;
    if (!strcmp(elem, "float")) return e.kind == K_Float;
    if (!strcmp(elem, "bool")) return e.kind == K_Bool;
    if (!strcmp(elem, "char")) return e.kind == K_Char;
    if (!strcmp(elem, "string")) return e.kind == K_String;
    if (e.kind == K_Class && !leafAlive(e)) return false;
    return isOf != NULL && isOf(e);
}
/* the element of a width (`x!int[8][]`, `x!float[32][]`: its E_ code), of a buffer (`x!byte[]`: -1, `x!word[]`: -2), else 0 (TYPING 4.2: an array of a
 * width fits only an array of exactly that width - an untyped array does not, its elements have no width) */
FIRE_FN int arrCastWidthElem(const char* elem) {
    if (!strcmp(elem, "byte")) return -1;
    if (!strcmp(elem, "word")) return -2;
    if (!strcmp(elem, "int[8]")) return E_I8;
    if (!strcmp(elem, "int[16]")) return E_I16;
    if (!strcmp(elem, "int[32]")) return E_I32;
    if (!strcmp(elem, "int[64]")) return E_I64;
    if (!strcmp(elem, "float[8]")) return E_F8;
    if (!strcmp(elem, "float[16]")) return E_F16;
    if (!strcmp(elem, "float[32]")) return E_F32;
    if (!strcmp(elem, "float[64]")) return E_F64;
    return 0;
}
/* an element of an untyped array that goes into a buffer: an int from 0 to 255 (`words`: an int from 0 to the largest word, or a word), or undefined (0) */
FIRE_FN bool bufElemFits(Value e, bool words) {
    if (e.kind == K_Undefined) return true;
    if (words) return e.kind == K_Word || (e.kind == K_Int && e.i >= 0 && (uint64_t)e.i <= FIRE_WORD_MASK);
    return e.kind == K_Int && e.i >= 0 && e.i <= 255;
}
FIRE_FN bool arrDisplaySame(const char* a, const char* b) {
    for (;;) {
        while (*a == ' ') a++;
        while (*b == ' ') b++;
        if (*a != *b) return false;
        if (!*a) return true;
        a++; b++;
    }
}
FIRE_FN bool arrCastFits(Value v, const char* elem, const char* plain, int rank, bool (*isOf)(Value), int depth) {
    Arr* a;
    uint32_t i;
    int width = arrCastWidthElem(elem);
    if (v.kind == K_Undefined) return true;
    if (width < 0 && depth == rank && v.kind == K_Buffer) return leafAlive(v) && (width == -1 ? bufOf(v)->elem == 1 : bufOf(v)->elem > 1);
    if (v.kind != K_Array || depth > 64) return false;
    if (!leafAlive(v)) return false;
    a = arrOf(v);
    if (depth < rank) {
        /* (an array of arrays carries the type of its elements - they are looked at one by one all the same, so that the test says what it said before) */
        if (a->typed && !((a->typed->flags & TU_CLASS) && arrClassIsArray(a->typed->unit))) return false;
        for (i = 0; i < a->length; i++) if (!arrCastFits(arrElemGet(a, i), elem, plain, rank, isOf, depth + 1)) return false;
        return true;
    }
    if (!strcmp(elem, "any")) return !a->typed;   /* (`x!any[]`, `x is of any[]`: an array without an element type) */
    if (width < 0 && !a->typed) {
        /* (an untyped array to a buffer, `x!byte[]`, `x!word[]` - TYPING phase 3: it passes when every element is a byte (an int 0..255) or a word (an int
         * 0..the largest word, a word), as an untyped literal is typed by its target; the declaration it goes to makes the buffer of it, checked the same) */
        for (i = 0; i < a->length; i++) if (!bufElemFits(arrElemGet(a, i), width != -1)) return false;
        return true;
    }
    if (width != 0) return a->typed && !(a->typed->flags & TU_CLASS) && (width == -1 ? a->typed->elem == E_U8 : (int)a->typed->elem == width);
    if (a->typed) {
        const ArrTyped* t = a->typed;
        if (t->flags & TU_CLASS) {
            const char* display = g_arrClasses && t->unit ? g_arrClasses[t->unit - 1].display : NULL;
            if (!display) return false;
            /* (an array of a generic class carries its type arguments, "List<int>": the cast names the class alone, `x!List[]`) */
            { size_t pn = strlen(plain); if (pn && !strncmp(display, plain, pn) && display[pn] == '<') return true; }
            { size_t en = strlen(elem); if (en && !strncmp(display, elem, en) && display[en] == '<') return true; }
            /* (arrays are invariant: a Dog[] is no Animal[] - TYPING 3.4; a class with type arguments, a lambda type: the same text, however it is spaced) */
            return arrDisplaySame(display, plain) || arrDisplaySame(display, elem);
        }
        if (!strcmp(elem, "int")) return t->elem >= E_I8 && t->elem <= E_I64;
        if (!strcmp(elem, "float")) return arrElemIsFloat(t->elem);
        if (!strcmp(elem, "bool")) return t->elem == E_Bool;
        if (!strcmp(elem, "char")) return t->elem == E_Char;
        return false;
    }
    for (i = 0; i < a->length; i++) if (!arrCastElemIs(arrElemGet(a, i), elem, isOf)) return false;
    return true;
}
/* ---- The choice of an overload by the full type of each parameter (SPEC 5.4.3, docs/spec/ARRAY_OVERLOADS.md): the scores of the VM (vmScore) and of
 * the generated code (OverloadScoreExpr) - eight times those of before 22.12.2026, so that the full types rank between them: a parameter that takes
 * every value of the kind (`any a[]` given a typed array, `generic List`) 4 below the exact one, one whose type names a type parameter (`T a[]`,
 * `List<T>`) 5, a number in another unit of the dimension 1, under `: any` 2, with a unit where none is declared 3, a lambda with another number of
 * parameters than the lambda type 6 (the parameter's check reports it). The type checker scores alike (StaticScore). ---- */
/* (FIRE_OV_UNTYPED: no match - an array without an element type where a typed array is declared: it fits only an `any[]` parameter, always
 * (DECISIONS Nachtrag 22.12.2026 (5), point 2: no exception to "cast required"); where no overload takes the call the exception asks for the cast) */
enum { FIRE_OV_NOMATCH = -1, FIRE_OV_UNTYPED = -2, FIRE_OV_UNDEF = 8, FIRE_OV_ANY = 80, FIRE_OV_OBJECT = 120, FIRE_OV_GENERIC = 160, FIRE_OV_IFACE = 240, FIRE_OV_INT2FLOAT = 7200, FIRE_OV_INT2WORD = 7600,
    FIRE_OV_ENUM2INT = 7680, FIRE_OV_EXACT = 8000, FIRE_OV_STEP = 8, FIRE_OV_UNIT_OTHER = 1, FIRE_OV_UNIT_ANY = 2, FIRE_OV_UNIT_PLAIN = 3, FIRE_OV_LOOSE = 4, FIRE_OV_OFPARAM = 5,
    FIRE_OV_LAMBDA_COUNT = 6, FIRE_OV_LAMBDA_FITS = 1 };
/* an array for a parameter `<elem>[]...` of rank `rank`: a typed array (a buffer) that `x is of <elem>[]` holds for - arrCastFits. `generic X`: an array of X
 * with whatever type arguments, behind the one that names them. `unit` (not 0; `elem` is then `int` or `float`, rank 1): an array of numbers of exactly
 * that unit - DECISIONS Nachtrag 22.12.2026 (5), point 4: what the checker has not proven the run time tests. */
FIRE_FN int ovArrayScoreU(Value v, const char* elem, const char* plain, int rank, bool (*isOf)(Value), uint32_t unit) {
    const ArrTyped* t;
    bool loose = false;
    if (!strncmp(elem, "generic ", 8)) { loose = true; elem += 8; }
    if (!strncmp(plain, "generic ", 8)) { loose = true; plain += 8; }
    if (v.kind == K_Buffer) return !unit && rank == 1 && arrCastWidthElem(elem) < 0 && arrCastFits(v, elem, plain, rank, isOf, 1) ? FIRE_OV_EXACT : FIRE_OV_NOMATCH;
    if (v.kind != K_Array) return FIRE_OV_NOMATCH;
    if (!leafAlive(v)) return FIRE_OV_EXACT;   /* (a destroyed array: the parameter's check reports it) */
    t = arrOf(v)->typed;
    if (!t) return FIRE_OV_UNTYPED;
    if (!arrCastFits(v, elem, plain, rank, isOf, 1)) return FIRE_OV_NOMATCH;
    if (unit) return rank == 1 && (t->flags & TU_UNIT) && !(t->flags & (TU_ANY | TU_DIMONLY)) && unitEq(t->unit, unit) ? FIRE_OV_EXACT : FIRE_OV_NOMATCH;
    /* (`generic X a[]`: an array made as one - an array of `X<int>` is another array type, arrays are invariant; its parameter's check would refuse it) */
    if (loose) return (t->flags & TU_CLASS) && g_arrClasses && t->unit && !strchr(g_arrClasses[t->unit - 1].display, '<') ? FIRE_OV_EXACT : FIRE_OV_NOMATCH;
    if (rank == 1 && !(t->flags & TU_CLASS) && (!strcmp(elem, "int") || !strcmp(elem, "float"))) {
        /* (an array of numbers with a unit is no array of plain numbers: the declaration refuses it - arrays are invariant) */
        if (t->flags & (TU_UNIT | TU_ANY | TU_DIMONLY)) return FIRE_OV_NOMATCH;
        /* (`int a[]` takes an array of every width of int, behind the parameter of exactly that width) */
        if ((!strcmp(elem, "int") && t->elem != E_I64) || (!strcmp(elem, "float") && t->elem != E_F64)) return FIRE_OV_EXACT - 1;
    }
    return FIRE_OV_EXACT;
}
FIRE_FN int ovArrayScore(Value v, const char* elem, const char* plain, int rank, bool (*isOf)(Value)) { return ovArrayScoreU(v, elem, plain, rank, isOf, 0); }
/* an array for a parameter that takes every array (an array of numbers of `: any` unit, of arrays of numbers with a unit): one without an element type exactly */
FIRE_FN int ovAnyArrayScore(Value v) {
    if (v.kind == K_Array && leafAlive(v) && arrOf(v)->typed == NULL) return FIRE_OV_EXACT;
    return v.kind == K_Array || v.kind == K_Buffer ? FIRE_OV_EXACT - FIRE_OV_LOOSE : FIRE_OV_NOMATCH;
}
/* `any a[]`: an array without an element type, and no other - an array of `int` is no array of `any`, as a `List<int>` is no `List<any>` (DECISIONS
 * Nachtrag 22.12.2026 (2), rule 1). Of rank above 1: every array of that depth, as before. */
FIRE_FN int ovUntypedArrayScore(Value v) {
    if (v.kind != K_Array) return FIRE_OV_NOMATCH;
    return !leafAlive(v) || arrOf(v)->typed == NULL ? FIRE_OV_EXACT : FIRE_OV_NOMATCH;
}
/* what the unit of a number takes off its score (-1: it does not fit). mode 0: no unit is declared; 1: `unit`; 2: its dimension (`: any m`); 3: `: any` */
FIRE_FN int ovUnitPenalty(Value v, int mode, uint32_t unit) {
    if (v.kind != K_Int && v.kind != K_Float) return 0;
    if (mode == 0) return v.unit != 0 && !unitIsUnitless(v.unit) ? FIRE_OV_UNIT_PLAIN : 0;
    if (mode == 3) return FIRE_OV_UNIT_ANY;
    if (mode == 2) return unitCompatible(v.unit, unit) ? FIRE_OV_UNIT_OTHER : -1;
    if (unitEq(v.unit, unit)) return 0;
    if ((unitIsUnitless(unit) && g_ud[v.unit].ulconv >= 0) || (unitIsUnitless(v.unit) && g_ud[unit].ulconv >= 0)) return FIRE_OV_UNIT_OTHER;
    return unitCompatible(v.unit, unit) ? FIRE_OV_UNIT_OTHER : -1;
}
/* a lambda for a lambda type of `n` parameters: the run time knows a lambda by the number of its parameters */
FIRE_FN int ovLambdaScore(Value v, int n) {
    if (v.kind != K_Lambda) return FIRE_OV_NOMATCH;
    return (int)lamOf(v)->nparams == n ? FIRE_OV_EXACT : FIRE_OV_EXACT - FIRE_OV_LAMBDA_COUNT;
}
/* ... and with its full signature (`declared`: the text of CheckLambdaTypes, lambdaSigFits): a lambda that does not fit the lambda type is no match, one
 * whose types are the declared ones ranks before one that only fits; a lambda that says nothing of its types fits every lambda type of its number of
 * parameters alike. `res`: the type arguments the text names (`t:`), NULL: none */
FIRE_FN int ovLambdaSigScore(Value v, int n, const char* declared, LamTRes res, void* rctx, bool (*isOf)(void* ctx, const char* a, const char* b), void* ctx) {
    char buf[512];   /* (small: the stack of a 16-bit target) */
    bool exact = false;
    if (v.kind != K_Lambda) return FIRE_OV_NOMATCH;
    if ((int)lamOf(v)->nparams != n) return FIRE_OV_EXACT - FIRE_OV_LAMBDA_COUNT;
    if (!declared || !declared[0]) return FIRE_OV_EXACT;
    if (!lambdaSigFits(v, res ? lamSubstT(declared, res, rctx, buf, sizeof buf) : declared, isOf, ctx, NULL, NULL, &exact)) return FIRE_OV_NOMATCH;
    return exact ? FIRE_OV_EXACT : FIRE_OV_EXACT - FIRE_OV_LAMBDA_FITS;
}
/* (the generated code: a score less `n` - not that of `undefined` or of no match; a number's score with its unit) */
FIRE_FN int ovMinus(int base, int n) { return base > FIRE_OV_UNDEF ? base - n : base; }
FIRE_FN int ovWithUnit(int base, Value v, int mode, uint32_t unit) {
    int penalty;
    if (base < 0 || v.kind == K_Undefined) return base;
    penalty = ovUnitPenalty(v, mode, unit);
    return penalty < 0 ? FIRE_OV_NOMATCH : base - penalty;
}
/* The ArgumentException of a call no overload takes because an argument is an array without an element type (SPEC 5.4.3). */
FIRE_COLD FIRE_FN void ovUntypedArrayError(const char* name) {
    char text[400];
    snprintf(text, sizeof text, "No overload of '%s' takes an array without an element type (a literal, an array that came through 'any'): only an 'any[]' parameter does - "
        "say the element type with a cast ('x!int[]') or pass a typed array.", name ? name : "?");
    fireError("ArgumentException", text);
}
/* The ArgumentException of a call whose overloads differ only in the types of a lambda type: the run time knows a lambda by the number of its parameters. */
FIRE_COLD FIRE_FN void ovLambdaTieError(const char* name) {
    char text[400];
    snprintf(text, sizeof text, "The overloads of '%s' differ only in the types of a lambda parameter, and a lambda that came through 'any' does not say which is meant - "
        "say its type with a cast ('f!(int lambda<int>)').", name ? name : "?");
    fireError("ArgumentException", text);
}

/* the text of an element `e` (at `i`) of an untyped array that is no byte (no word) of the buffer `typeName` */
FIRE_FN void bufElemText(Value e, uint32_t i, bool words, const char* typeName, char* text, size_t cap) {
    if (e.kind == K_Int)
        snprintf(text, cap, "Cannot convert an array to '%s': its element %u is %lld, no %s (%s) - 'copy$%s x' cuts the elements.", typeName, (unsigned)i, (long long)e.i,
            words ? "word" : "byte", words ? "an int from 0 to the largest word" : "an int from 0 to 255", typeName);
    else snprintf(text, cap, "Cannot convert an array to '%s': its element %u is of type '%s', not '%s'.", typeName, (unsigned)i,
            e.kind == K_Class && leafAlive(e) ? className(asObj(e)->cls) : kindName(e), words ? "word" : "byte");
}
/* The ArgumentException of an array cast that does not hold: what the value is, and the first element that does not fit (an untyped array). */
FIRE_COLD FIRE_FN void arrCastFailed(Value v, const char* elem, const char* typeName, int rank, bool (*isOf)(Value)) {
    char text[300];
    if (v.kind == K_Buffer && leafAlive(v) && (strcmp(typeName, "byte[]") == 0 || strcmp(typeName, "word[]") == 0)) {   /* (the other kind of buffer: what it holds) */
        bool words = bufOf(v)->elem > 1;
        snprintf(text, sizeof text, "Cannot convert a buffer of %s to '%s' - %s", words ? "machine words" : "bytes", typeName,
            words ? "its elements are words: 'w.ToLittleEndian()' gives its bytes." : "'copy!word[] x' makes words of its bytes.");
        fireError("ArgumentException", text);
        return;
    }
    if (v.kind != K_Array) { castFailed(v, typeName); return; }
    if (!leafAlive(v)) { snprintf(text, sizeof text, "Cannot convert a destroyed array to '%s'.", typeName); fireError("ArgumentException", text); return; }
    {
        Arr* a = arrOf(v);
        uint32_t i;
        if (rank == 1 && arrCastWidthElem(elem) < 0 && !a->typed) {
            for (i = 0; i < a->length; i++) if (!bufElemFits(arrElemGet(a, i), arrCastWidthElem(elem) != -1)) break;
            bufElemText(i < a->length ? arrElemGet(a, i) : Undef(), i, arrCastWidthElem(elem) != -1, typeName, text, sizeof text);
        } else if (rank == 1 && arrCastWidthElem(elem) != 0 && !a->typed)
            snprintf(text, sizeof text, "Cannot convert an array without an element type to '%s' (its elements have no width - 'copy!%s x' converts them).", typeName, typeName);
        else if (a->typed) snprintf(text, sizeof text, "Cannot convert an array of %s to '%s'.", arrTypeName(a->typed->elem, a->typed->unit, a->typed->flags), typeName);
        else if (rank > 1) snprintf(text, sizeof text, "Cannot convert an array to '%s': an element is no array of the type.", typeName);
        else {
            for (i = 0; i < a->length; i++) if (!arrCastElemIs(arrElemGet(a, i), elem, isOf)) break;
            {
                Value e = i < a->length ? arrElemGet(a, i) : Undef();
                snprintf(text, sizeof text, "Cannot convert an array to '%s': its element %u is of type '%s', not '%s'.", typeName, (unsigned)i,
                    e.kind == K_Class && leafAlive(e) ? className(asObj(e)->cls) : kindName(e), elem);
            }
        }
        fireError("ArgumentException", text);
    }
}

/* ---- an array, a buffer, a string as an `IEnumerable<T>` (TYPING 4.8): a string is an enumeration of `char`, a buffer of `byte` (`word`), an array of its
 * element type - T is `out`: a `Dog[]` is an `IEnumerable<Animal>`; a `byte[]` no `IEnumerable<int>` statically (4.1) - at run time a `byte` type argument is an `int` (no width in the type texts), so there it fits. The VM does the same by its texts (vmEnumFits). ---- */
/* the element type of `v` as a type text ("char", "byte", "int", the class of a typed array); "any" for an array without an element type */
FIRE_FN const char* fireEnumElemText(Value v) {
    if (v.kind == K_String) return "char";
    if (v.kind == K_Buffer) return leafAlive(v) && bufOf(v)->elem > 1 ? "word" : "byte";
    if (v.kind == K_Array && leafAlive(v) && arrOf(v)->typed) {
        const ArrTyped* t = arrOf(v)->typed;
        if (t->flags & TU_CLASS) return g_arrClasses && t->unit ? g_arrClasses[t->unit - 1].display : "any";
        return arrElemName(t->elem);   /* (with its width, "int[16]", "byte": a type argument says it too since feature level 7) */
    }
    return "any";
}
/* the plain kind of an element text with a width: "int" of "int[16]" and "byte", "float" of "float[32]"; the text itself otherwise */
FIRE_FN const char* fireEnumPlainKind(const char* e) {
    TNum n;
    return targNumParse(e, strlen(e), &n) ? (n.isFloat ? "float" : "int") : e;
}
/* (the head of a display: "int : cm" -> "int", "List<int>" -> "List") */
FIRE_FN bool fireDisplayHeadIs(const char* display, const char* name) {
    size_t n = strlen(name);
    return strncmp(display, name, n) == 0 && (!display[n] || display[n] == ' ' || display[n] == '<');
}
FIRE_FN bool fireEnumFitsTA(Value v, const TArg* want) {
    const char* e;
    if (targIsAny(want)) return true;
    if (v.kind != K_String && !leafAlive(v)) return true;
    e = fireEnumElemText(v);
    if (v.kind == K_String || v.kind == K_Buffer || (v.kind == K_Array && arrOf(v)->typed && !(arrOf(v)->typed->flags & TU_CLASS)))
        /* (with the width: an `int[8] a[]` is an `IEnumerable<int[8]>`, a buffer an `IEnumerable<byte>`, an `int[]` neither. Read as the plain kind every
         * width fits, as before the type arguments carried one: an `int[8] a[]` and a buffer are an `IEnumerable<int>` too - T is `out`, a narrow number
         * read as an `int` loses nothing) */
        return !want->nargs && (fireDisplayHeadIs(want->display, e) || fireDisplayHeadIs(want->display, fireEnumPlainKind(e)));
    if (v.kind != K_Array) return false;
    {
        Arr* a = arrOf(v);
        uint32_t i;
        if (a->typed) {   /* (an array of a class: the class - its bases and interfaces - then, for a T with type arguments, each element) */
            const ArrClass* ac = g_arrClasses && a->typed->unit ? &g_arrClasses[a->typed->unit - 1] : NULL;
            char head[160];
            size_t hn = 0;
            if (!ac) return false;
            /* (an array of a generic class names its type arguments, "List<int>": the class first, then each element) */
            while (ac->display[hn] && ac->display[hn] != '<' && hn + 1 < sizeof head) { head[hn] = ac->display[hn]; hn++; }
            head[hn] = 0;
            if (!(fireDisplayHeadIs(want->display, head) || (ac->isA && typeNameIn(want->display, ac->isA)))) return false;
            if (!want->nargs) return true;
        }
        for (i = 0; i < a->length; i++) {
            Value x = arrElemGet(a, i);
            if (x.kind == K_Undefined) continue;
            if (!want->holds(x) || !objFitsTArgs(x, want)) return false;
        }
        return true;
    }
}
/* "IEnumerable<string>" for what `v` is as an enumeration (the message of a declaration or a cast that it does not fit); "IReadOnlyList<string>" where `as`
 * (the declared type, may be NULL) is an IReadOnlyList */
FIRE_FN void fireEnumViewText(Value v, const char* as, char* out, size_t cap) {
    snprintf(out, cap, "%s<%s>", as && strstr(as, "IReadOnlyList<") ? "IReadOnlyList" : "IEnumerable", fireEnumElemText(v));
}
/* the same with the declaration's head and its type argument (the generated check of a declaration `IEnumerable<T>`) */
FIRE_COLD FIRE_FN void guardEnumTAFailed(Value v, const char* head, const TArg* want, const char* what);
/* `IEnumerable<int> xs` given a `string[]`: "Parameter 'xs' is of type IEnumerable<int>, not IEnumerable<string> (an array)." (the VM: the same text) */
FIRE_COLD FIRE_FN void guardEnumFailed(Value v, const char* declared, const char* what) {
    char text[600], has[200];
    fireEnumViewText(v, declared, has, sizeof has);
    snprintf(text, sizeof text, "%s is of type %s, not %s (%s).", what, declared, has, v.kind == K_String ? "a string" : v.kind == K_Buffer ? "a buffer" : "an array");
    fireError("ArgumentException", text);
}

FIRE_COLD FIRE_FN void guardEnumTAFailed(Value v, const char* head, const TArg* want, const char* what) {
    char declared[300];
    snprintf(declared, sizeof declared, "%s<%s>", head, want ? want->display : "any");
    guardEnumFailed(v, declared, what);
}
/* A `byte` declaration holds a byte buffer (SPEC 8.4.2; the VM: BufferFromArrayValue): the array `v` stored there is replaced by a buffer with its elements -
 * THE conversion of an array into a buffer (an int is cut to 8 bits like `buffer[i] = 300`, `undefined` is 0, anything else an ArgumentException: then false
 * and *out stays). The buffer gets the owner of the array (an inner one's: the outer array), `list` when the array has none (it travels). At depth `rank` the
 * inner arrays are converted. A buffer and every other value stay as they are. */
FIRE_FN bool bufFromArray(Value v, int rank, int depth, OwnList* list, Value* out, bool words) {
    Arr* a;
    Buf* b;
    uint32_t i;
    char text[240];
    *out = v;
    /* (a `byte`/`word` declaration holds a buffer, an array that becomes one, or nothing - like `int a[]` holds an array; the VM: BufferFromArrayValue) */
    if (v.kind != K_Array && v.kind != K_Buffer && v.kind != K_Undefined) {
        snprintf(text, sizeof text, "A %s buffer is declared here, not %s.", words ? "word" : "byte", coerceKindName(v.kind));
        fireError("ArgumentException", text);
        return false;
    }
    if (v.kind != K_Array || !leafAlive(v) || depth > 64) return true;
    a = arrOf(v);
    if (depth < rank) {
        Value* items = arrValues(a);
        if (!items) return true;
        for (i = 0; i < a->length; i++) { Value r; if (!bufFromArray(items[i], rank, depth + 1, a->parts ? a->parts : list, &r, words)) return false; items[i] = r; }
        return true;
    }
    if (a->typed && !(!words && !(a->typed->flags & TU_CLASS) && a->typed->elem == E_U8)) {
        /* (an array with an element type of its own is no buffer: no conversion inside a container - TYPING 4.1, 4.10, phase 3) */
        char tn[64];
        snprintf(tn, sizeof tn, "%s", arrTypeName(a->typed->elem, a->typed->unit, a->typed->flags));
        snprintf(text, sizeof text, "An array of %s cannot be stored where a %s buffer is declared - no conversion inside a container: 'copy!%s[] x' converts it (checked).",
            tn, words ? "word" : "byte", words ? "word" : "byte");
        fireError("ArgumentException", text);
        return false;
    }
    for (i = 0; i < a->length; i++) {
        Value e = arrElemGet(a, i);
        if (e.kind != K_Int && e.kind != K_Undefined && !(words && e.kind == K_Word)) {
            if (words) snprintf(text, sizeof text, "An element of a word buffer must be an int or a word, not %s.", coerceKindName(e.kind));
            else snprintf(text, sizeof text, "An element of a byte buffer must be an int, not %s.", coerceKindName(e.kind));
            fireError("ArgumentException", text);
            return false;
        }
        if (!bufElemFits(e, words)) {
            /* (`!` checks: an element that does not fit is the ArgumentException, it is not cut - TYPING 4.2.1, phase 3) */
            snprintf(text, sizeof text, "An element of a %s buffer must be %s, not %lld (element %u) - 'copy$%s[] x' cuts the elements.", words ? "word" : "byte",
                words ? "an int from 0 to the largest word" : "an int from 0 to 255", (long long)e.i, (unsigned)i, words ? "word" : "byte");
            fireError("ArgumentException", text);
            return false;
        }
    }
    if (words) {
        /* a buffer of machine words (SPEC 8.10; the VM: BufferFromArrayValue): an int or a word cut to the width, `undefined` 0 */
        b = allocBufOf(a->length, FIRE_WORD_ELEM, a->h.owner ? a->h.owner : list);
        for (i = 0; i < a->length; i++) { Value e = arrElemGet(a, i); bufWordSet(b, i, e.kind == K_Int ? (uint64_t)(int64_t)e.i & FIRE_WORD_MASK : e.kind == K_Word ? e.w : 0); }
        *out = BufV(b);
        return true;
    }
    b = allocBuf(a->length, a->h.owner ? a->h.owner : list);
    for (i = 0; i < a->length; i++) { Value e = arrElemGet(a, i); b->data[i] = e.kind == K_Int ? (uint8_t)e.i : 0; }
    *out = BufV(b);
    return true;
}
/* OpCode.TypeArray of a `byte` declaration: the value converted (bufFromArray); of an exception the value as it was (the generated code looks at the
 * unwinding flag). */
FIRE_FN Value typeBuffer(Value v, int rank, OwnList* list) {
    Value r;
    if (!bufFromArray(v, rank, 1, list, &r, false)) return v;
    return r;
}
/* The same for a `word` declaration: a buffer of machine words (SPEC 8.10). */
FIRE_FN Value typeWordBuffer(Value v, int rank, OwnList* list) {
    Value r;
    if (!bufFromArray(v, rank, 1, list, &r, true)) return v;
    return r;
}
/* A negative size of `new int[n]` / `new byte[n]`: the VM's catchable ArgumentException (OpNewArray, MakeBuffer); undefined - the exception unwinds. */
FIRE_COLD FIRE_FN Value sizeError(int64_t n, bool buffer) {
    char text[96];
    if (buffer) snprintf(text, sizeof text, "Invalid byte buffer size %lld (must be >= 0).", (long long)n);
    else snprintf(text, sizeof text, "Invalid array size %lld.", (long long)n);
    return fireError("ArgumentException", text);
}
/* A size above 2147483647 elements (`new int[3000000000]`): more than an array or a buffer can hold - the OutOfMemoryException (docs/language/14-exceptions.md). */
FIRE_COLD FIRE_FN Value sizeTooLarge(int64_t n, bool buffer) {
    char text[120];
    snprintf(text, sizeof text, "%s of %lld elements is larger than one can be (at most 2147483647).", buffer ? "A byte buffer" : "An array", (long long)n);
    return fireError("OutOfMemoryException", text);
}
/* `word a[] = new int[n]`, `new word[n]`, `word a[n]` (NewArray right before TypeArray): n zero words at once. */
FIRE_FN Value newWordBuffer(Value size, OwnList* list) {
    if (size.kind == K_Word) size = Int((int64_t)size.w);   /* (a word as a size: its bits as an int, like the VM) */
    if (FIRE_UNLIKELY(size.kind == K_Int && size.i < 0)) return sizeError(size.i, false);
    if (FIRE_UNLIKELY(size.kind != K_Int)) return kindError("An array size must be an int, not %s.", size.kind);   /* (the VM's ArgumentException, OpNewArray) */
    if (size.i > 0x7FFFFFFF) return sizeTooLarge(size.i, false);
    { Buf* b = allocBufOr((uint32_t)size.i, FIRE_WORD_ELEM, list, true); return b ? BufV(b) : fire_oomThrow(); }
}

/* `int[8] a[] = new int[n]` (NewArray right before TypeArray): the packed array made at once - header, ArrTyped and the numbers in one block. */
FIRE_FN Value newTypedArray(Value size, uint8_t elem, uint32_t unit, uint8_t flags, Value unitText, OwnList* list) {
    size_t head = FIRE_HDR(Arr) + ((sizeof(ArrTyped) + 7u) & ~(size_t)7u);
    uint32_t length, i;
    Arr* a;
    ArrTyped* t;
    if (size.kind == K_Word) size = Int((int64_t)size.w);   /* (a word as a size: its bits as an int, like the VM) */
    if (FIRE_UNLIKELY(size.kind == K_Int && size.i < 0)) return sizeError(size.i, false);
    if (FIRE_UNLIKELY(size.kind != K_Int)) return kindError("An array size must be an int, not %s.", size.kind);   /* (the VM's ArgumentException, OpNewArray) */
    if (size.i > 0x7FFFFFFF) return sizeTooLarge(size.i, false);
    if (flags & (TU_DIMONLY | TU_ANY)) {   /* (keeps Values, see arrMakeTyped) */
        Arr* va = allocArrOr((uint32_t)size.i, list, true);
        Value r;
        if (!va) return fire_oomThrow();
        r = ArrV(va);
        typeArray(r, elem, 1, unit, flags, unitText, 1);
        return r;
    }
    length = (uint32_t)size.i;
    a = (Arr*)dataAlloc(head + 1, length, arrElemSize(elem));
    if (FIRE_UNLIKELY(!a)) return fire_oomThrow();
    a->h.okind = O_Array;
    a->h.flags = 0;
    a->length = length;
    a->parts = NULL;
    t = (ArrTyped*)((char*)a + FIRE_HDR(Arr));
    memset(t, 0, sizeof *t);
    t->elem = elem; t->unit = unit; t->flags = flags; t->unitText = unitText;
    t->data = (char*)a + head;
    t->packed = 1;
    a->typed = t;
    /* (a defined array starts at 0, any other undefined) */
    /* (the first element by arrPackedSet, the rest as copies of its bits - one plain loop per element size instead of a call per element) */
    if (length > 0) {
        arrPackedSet(a, 0, (flags & TU_DEFINED) ? arrZero(t) : Undef());
        switch (arrElemSize(elem)) {
            case 1: { uint8_t x = ((uint8_t*)t->data)[0]; for (i = 1; i < length; i++) ((uint8_t*)t->data)[i] = x; break; }
            case 2: { uint16_t x = ((uint16_t*)t->data)[0]; for (i = 1; i < length; i++) ((uint16_t*)t->data)[i] = x; break; }
            case 4: { uint32_t x = ((uint32_t*)t->data)[0]; for (i = 1; i < length; i++) ((uint32_t*)t->data)[i] = x; break; }
            case 8: { uint64_t x = ((uint64_t*)t->data)[0]; for (i = 1; i < length; i++) ((uint64_t*)t->data)[i] = x; break; }
            default: { Value first = arrPackedGet(a, 0); for (i = 1; i < length; i++) arrPackedSet(a, i, first); break; }
        }
    }
    slotAcquire(&a->h);
    ownLink(list, &a->h);
    return ArrV(a);
}

/* A copy of a packed array (copy, taking, sync) made at once like newTypedArray - the numbers only, no Values beside them (on 16-bit DOS those would not fit).
 * NULL when `src` is not packed (the caller then makes an array of Values). */
FIRE_FN Arr* packedCopy(const Arr* src, OwnList* list) {
    const ArrTyped* s = src->typed;
    size_t head = FIRE_HDR(Arr) + ((sizeof(ArrTyped) + 7u) & ~(size_t)7u);
    Arr* a;
    ArrTyped* t;
    if (!s || !s->packed) return NULL;
    a = (Arr*)dataAlloc(head + 1, src->length, arrElemSize(s->elem));
    if (FIRE_UNLIKELY(!a)) allocFailed();
    a->h.okind = O_Array;
    a->h.flags = 0;
    a->length = src->length;
    a->parts = NULL;
    t = (ArrTyped*)((char*)a + FIRE_HDR(Arr));
    memset(t, 0, sizeof *t);
    t->elem = s->elem; t->unit = s->unit; t->flags = s->flags; t->unitText = s->unitText;
    t->data = (char*)a + head;
    t->packed = 1;
    a->typed = t;
    dataCopy(t->data, s->data, (uint32_t)((uint64_t)src->length * arrElemSize(s->elem)));
    if (s->real) {
        t->real = (uint8_t*)fire_malloc((src->length + 7) / 8);
        if (FIRE_UNLIKELY(!t->real)) allocFailed();
        memcpy(t->real, s->real, (src->length + 7) / 8);
    }
    slotAcquire(&a->h);
    ownLink(list, &a->h);
    return a;
}

/* A copy of the typed array `src` (copy, taking, sync): `dst` (new, untyped, `undefined` elements) gets its type; a packed one its numbers too (true: the
 * caller copies no elements). */
FIRE_FN bool arrCopyTyped(Arr* dst, const Arr* src) {
    const ArrTyped* s = src->typed;
    ArrTyped* t;
    if (!s) return false;
    t = arrTypedNew(s->elem, s->unit, s->flags, s->unitText);
    t->own |= AT_INLINE;
    dst->typed = t;
    if (!s->packed) { t->data = (char*)dst + FIRE_HDR(Arr); return false; }
    t->data = dataAlloc(1, src->length, arrElemSize(s->elem));
    if (FIRE_UNLIKELY(!t->data)) allocFailed();
    dataCopy(t->data, s->data, (uint32_t)((uint64_t)src->length * arrElemSize(s->elem)));
    t->own |= AT_DATA;
    t->packed = 1;
    if (s->real) {
        t->real = (uint8_t*)fire_malloc((src->length + 7) / 8);
        if (FIRE_UNLIKELY(!t->real)) allocFailed();
        memcpy(t->real, s->real, (src->length + 7) / 8);
    }
    return true;
}

/* `__array_copy(src, dst, count)` (the prelude: List.Grow<int>/<float>): the first `count` elements of src into dst - the packed numbers in one block when
 * both are packed of the same element and unit (with the marks of real hint values), else one by one like `dst[i] = src[i]`. */
FIRE_FN Value arrayGet(Value a, Value i);
FIRE_FN Value arraySet(Value a, Value i, Value v);
FIRE_FN Value fire_arrayCopy(Value src, Value dst, Value count) {
    Arr *s, *d;
    uint32_t n, i;
    if (src.kind != K_Array || dst.kind != K_Array || count.kind != K_Int) return fireError("ArgumentException", "__array_copy needs two arrays and a count.");
    if (!leafAlive(src) || !leafAlive(dst)) return fireError("DestroyedException", "Access to a destroyed array.");
    s = arrOf(src); d = arrOf(dst);
    if (count.i < 0 || (uint64_t)count.i > s->length || (uint64_t)count.i > d->length) return fireError("IndexOutOfBoundsException", "__array_copy: the count is outside the arrays.");
    n = (uint32_t)count.i;
    if (s->typed && d->typed && s->typed->packed && d->typed->packed && s->typed->elem == d->typed->elem && s->typed->unit == d->typed->unit
        && (s->typed->flags & ~TU_DEFINED) == (d->typed->flags & ~TU_DEFINED) && (!(d->typed->flags & TU_DEFINED) || (s->typed->flags & TU_DEFINED))) {
        dataCopy(d->typed->data, s->typed->data, (uint32_t)((uint64_t)n * arrElemSize(s->typed->elem)));
        if (s->typed->real || d->typed->real) for (i = 0; i < n; i++) arrSetReal(d->typed, i, d->length, arrIsReal(s->typed, i));
        return Undef();
    }
    /* (two arrays of Values that hold the same - an untyped target, or both typed alike (`Point a[]`): what arraySet would do for each, without its checks -
     * the prelude's List.Grow of a List<Point>) */
    if (arrValues(s) && arrValues(d) && s != d
        && (!d->typed || (s->typed && s->typed->elem == d->typed->elem && s->typed->unit == d->typed->unit && s->typed->flags == d->typed->flags))) {
        const Value* from = arrValues(s);
        Value* to = arrValues(d);
        for (i = 0; i < n; i++) {
            Value v = from[i], old = to[i];
            to[i] = v;
            FIRE_DOM_STORE(&d->h, v);
            retainQ(v);
            releaseQ(old);
        }
        return Undef();
    }
    for (i = 0; i < n; i++) { arraySet(dst, Int((FireInt)i), arrayGet(src, Int((FireInt)i))); if (FIRE_UNLIKELY(g_unwind.active)) break; }
    return Undef();
}
/* `__array_copy(src, dst, count, srcAt, dstAt)`: `count` elements from `src[srcAt]` on to `dst[dstAt]` on - also within one array (the prelude's
 * List.RemoveAt/Insert/SortBy and the Resize of a Dictionary/HashSet). The elements move as they are, without the checks of an assignment: an element that
 * was destroyed after it went in moves along (SPEC 2.5 - a store of a destroyed object into a typed declaration is the DestroyedException). */
FIRE_FN Value fire_arrayMove(Value src, Value dst, Value count, Value srcAt, Value dstAt) {
    Arr *s, *d;
    uint32_t n, so, dO, i;
    if (src.kind != K_Array || dst.kind != K_Array || count.kind != K_Int || srcAt.kind != K_Int || dstAt.kind != K_Int)
        return fireError("ArgumentException", "__array_copy needs two arrays, a count and two places.");
    if (!leafAlive(src) || !leafAlive(dst)) return fireError("DestroyedException", "Access to a destroyed array.");
    s = arrOf(src); d = arrOf(dst);
    if (count.i < 0 || srcAt.i < 0 || dstAt.i < 0 || (uint64_t)count.i + (uint64_t)srcAt.i > s->length || (uint64_t)count.i + (uint64_t)dstAt.i > d->length)
        return fireError("IndexOutOfBoundsException", "__array_copy: the count is outside the arrays.");
    n = (uint32_t)count.i; so = (uint32_t)srcAt.i; dO = (uint32_t)dstAt.i;
    if (n == 0 || (s == d && so == dO)) return Undef();
    if (s->typed && d->typed && s->typed->packed && d->typed->packed && s->typed->elem == d->typed->elem && s->typed->unit == d->typed->unit
        && (s->typed->flags & ~TU_DEFINED) == (d->typed->flags & ~TU_DEFINED) && (!(d->typed->flags & TU_DEFINED) || (s->typed->flags & TU_DEFINED))) {
        size_t size = arrElemSize(s->typed->elem);
        memmove((char*)d->typed->data + (size_t)dO * size, (const char*)s->typed->data + (size_t)so * size, (size_t)n * size);
        if (s->typed->real || d->typed->real) {
            if (s == d && dO > so) { for (i = n; i-- > 0;) arrSetReal(d->typed, dO + i, d->length, arrIsReal(s->typed, so + i)); }
            else for (i = 0; i < n; i++) arrSetReal(d->typed, dO + i, d->length, arrIsReal(s->typed, so + i));
        }
        return Undef();
    }
    if (arrValues(s) && arrValues(d)
        && (!d->typed || (s->typed && s->typed->elem == d->typed->elem && s->typed->unit == d->typed->unit && s->typed->flags == d->typed->flags))) {
        Value* from = arrValues(s);
        Value* to = arrValues(d);
        bool back = s == d && dO > so;   /* (within one array towards the end: from the last one, so that none is overwritten before it moved) */
        for (i = 0; i < n; i++) {
            uint32_t k = back ? n - 1 - i : i;
            Value v = from[so + k], old = to[dO + k];
            to[dO + k] = v;
            FIRE_DOM_STORE(&d->h, v);
            retainQ(v);
            releaseQ(old);
        }
        return Undef();
    }
    if (s == d && dO > so) { for (i = n; i-- > 0;) { arraySet(dst, Int((FireInt)(dO + i)), arrayGet(src, Int((FireInt)(so + i)))); if (FIRE_UNLIKELY(g_unwind.active)) break; } }
    else for (i = 0; i < n; i++) { arraySet(dst, Int((FireInt)(dO + i)), arrayGet(src, Int((FireInt)(so + i)))); if (FIRE_UNLIKELY(g_unwind.active)) break; }
    return Undef();
}

/* An index that is no int (from `any`: `a["x"]`) of an array, a buffer or a string (FIRE_INDEXABLE): the VM's catchable ArgumentException (a destroyed array
 * or buffer is the DestroyedException first, as there). Of anything else the error of the target comes. */
FIRE_COLD FIRE_FN Value indexKindError(Value a, Value i) {
    if (a.kind != K_String && !leafAlive(a)) return destroyedError(a);
    return kindError("An index must be an int, not %s.", i.kind);
}
#define FIRE_INDEXABLE(a) ((a).kind == K_Array || (a).kind == K_Buffer || (a).kind == K_String)
FIRE_FN Value arrayGet(Value a, Value i) {
    char text[160];
    if (FIRE_LIKELY(a.kind == K_Array && i.kind == K_Int)) {
        Arr* arr;
        if (FIRE_UNLIKELY(!leafAlive(a))) return destroyedError(a);
        arr = arrOf(a);
        if (FIRE_UNLIKELY((uint64_t)i.i >= arr->length)) return indexError("Array index", i.i, arr->length);
        {   /* (a fire thread takes a string or lambda of an array of the shared domain - FIRE_DOM_TAKE) */
            Value e = arrElemGet(arr, (uint32_t)i.i);
            FIRE_DOM_TAKE(&arr->h, e);
            return e;
        }
    }
    if (i.kind == K_Word && (a.kind == K_Array || a.kind == K_Buffer || a.kind == K_String)) return arrayGet(a, Int((int64_t)(uint64_t)i.w));   /* (a word as an index: its bits as an int) */
    if (FIRE_UNLIKELY(i.kind != K_Int) && FIRE_INDEXABLE(a)) return indexKindError(a, i);   /* (the value of resume() when it is resumed) */
    if (a.kind == K_Buffer) {
        Buf* b;
        if (FIRE_UNLIKELY(!leafAlive(a))) return destroyedError(a);
        b = bufOf(a);
        if ((uint64_t)i.i >= b->length) return indexError("Array index", i.i, b->length);
        if (FIRE_UNLIKELY(b->elem != 1)) return WordV(bufWordGet(b, (uint32_t)i.i));   /* (a buffer of machine words) */
        return Int(FIRE_BUF_LD(&b->data[i.i]));
    }
    if (a.kind == K_String) {
        const Str* s = strOf(a);
        if ((uint64_t)i.i >= s->length) return indexError("String index", i.i, s->length);
        return Char(s->data[i.i]);
    }
    snprintf(text, sizeof text, "Index access ('[]') on a value of type %s is not possible (neither an array nor a class with a 'GetIndex' method).", coerceKindName(a.kind));
    fireError("ArgumentException", text);
    return Undef();
}

/* `a[i] = v`; the array holds a count of the new element and lets go of the old one. The result is the value stored: of a typed array the converted one
 * (`a[0] = 300` in an int[8] array is 44), which is also what the assignment yields. */
/* CheckElementWidth (TYPING 8 phase 4): a number stored through an array whose static type is not known (`any a = buf; a[0] = 300`) must fit the width of its
 * element - a byte buffer, a word buffer, an array of a width (`int[8]`, `float[32]`) - like `!`: else the ArgumentException; the element store itself
 * (arraySet) cuts, as a compound assignment does. A value that is no number, an array without a width or with a unit, anything else: left to the store. */
FIRE_FN Value checkElementWidth(Value a, Value v) {
    if (!(v.kind == K_Int || v.kind == K_Word || v.kind == K_Float) || !(a.kind == K_Buffer || a.kind == K_Array) || !leafAlive(a)) return v;
    if (a.kind == K_Buffer) {
        if (bufOf(a)->elem == 1) return v.kind == K_Float ? v : convertWidthChecked(v, 8, false, true);
        return v.kind == K_Float ? v : wordOfChecked(v, true);
    }
    {
        const ArrTyped* t = arrOf(a)->typed;
        uint8_t e;
        if (!t || (t->flags & (TU_CLASS | TU_UNIT | TU_DIMONLY | TU_ANY))) return v;
        e = t->elem;
        if (e == E_I8 || e == E_I16 || e == E_I32 || e == E_U8) return v.kind == K_Float ? v : convertWidthChecked(v, arrElemBits(e), false, e == E_U8);
        if (e == E_F8 || e == E_F16 || e == E_F32) return v.kind == K_Word ? v : convertWidthChecked(v, arrElemBits(e), true, false);
        return v;
    }
}
FIRE_FN Value arraySet(Value a, Value i, Value v) {
    char text[160];
    if (FIRE_LIKELY(a.kind == K_Array && i.kind == K_Int)) {
        Arr* arr;
        Value old;
        Value* items;
        if (FIRE_UNLIKELY(!leafAlive(a))) { destroyedError(a); return v; }
        arr = arrOf(a);
        if (FIRE_UNLIKELY(arr->typed != NULL)) {
            /* a typed array: the value is converted, or it is the exception - before the index is checked, like in the VM */
            bool ok;
            ArrTyped* ft = arr->typed;
            /* (the common case at once: a plain number - no unit, no width of its own - into a packed array of whole-width numbers without a unit, in
             * range, not the hint of undefined, no element marked `real`: what arrElemConvert and arrPackedSet would do comes down to the C store) */
            if (ft->packed && !ft->real && !(ft->flags & (TU_UNIT | TU_DIMONLY | TU_ANY)) && (uint64_t)i.i < arr->length && v.unit == 0 && v.wide == 0) {
                if (ft->elem == E_I64 && v.kind == K_Int && (FireInt)v.i != FIRE_INT_UNDEF) { ((FireInt*)ft->data)[i.i] = (FireInt)v.i; return v; }
                if (ft->elem == E_F64 && v.kind == K_Float && !fire_realIsHint(v.f)) { ((Real*)ft->data)[i.i] = v.f; return v; }
            }
            v = arrElemConvert(arr->typed, v, &ok);
            if (!ok) return v;
            if (FIRE_UNLIKELY((uint64_t)i.i >= arr->length)) { indexError("Array index", i.i, arr->length); return v; }
            if (arr->typed->packed) { arrPackedSet(arr, (uint32_t)i.i, v); return v; }
        } else if (FIRE_UNLIKELY((uint64_t)i.i >= arr->length)) { indexError("Array index", i.i, arr->length); return v; }
        items = arrValues(arr);
        old = items[i.i];
        items[i.i] = v;
        FIRE_DOM_STORE(&arr->h, v);
        retain(v);
        release(old);
        return v;
    }
    if (i.kind == K_Word && (a.kind == K_Array || a.kind == K_Buffer || a.kind == K_String)) return arraySet(a, Int((int64_t)(uint64_t)i.w), v);   /* (a word as an index: its bits as an int) */
    if (FIRE_UNLIKELY(i.kind != K_Int) && FIRE_INDEXABLE(a)) { indexKindError(a, i); return v; }
    if (a.kind == K_Buffer) {
        Buf* b;
        if (FIRE_UNLIKELY(!leafAlive(a))) { destroyedError(a); return v; }
        b = bufOf(a);
        if (FIRE_UNLIKELY(b->elem != 1)) {
            /* a buffer of machine words (SPEC 8.10): an int or a word, cut to the width */
            Value stored;
            if (v.kind != K_Int && v.kind != K_Word) {
                snprintf(text, sizeof text, "An element of a word buffer must be an int or a word, not %s.", coerceKindName(v.kind));   /* (the same text in the VM) */
                fireError("ArgumentException", text);
                return v;
            }
            if ((uint64_t)i.i >= b->length) { indexError("Array index", i.i, b->length); return v; }
            stored = wordOf(v, true);
            bufWordSet(b, (uint32_t)i.i, stored.w);
            return stored;
        }
        if (v.kind == K_Word) v = Int((int64_t)(uint64_t)v.w);   /* (a word into a byte buffer: cut like an int) */
        if (v.kind != K_Int) {
            snprintf(text, sizeof text, "An element of a byte buffer must be an int, not %s.", coerceKindName(v.kind));   /* (the same text in the VM) */
            fireError("ArgumentException", text);
            return v;
        }
        if ((uint64_t)i.i >= b->length) { indexError("Array index", i.i, b->length); return v; }
        FIRE_BUF_ST(&b->data[i.i], (uint8_t)v.i);
        return v;
    }
    if (a.kind == K_String) { fireError("ArgumentException", "Strings are immutable - 's[i] = ...' is not possible (Replace/Substring return a new string)."); return v; }
    snprintf(text, sizeof text, "Index assignment ('[]=') on a value of type %s is not possible (neither an array nor a class with a 'SetIndex' method).", coerceKindName(a.kind));
    fireError("ArgumentException", text);
    return v;
}

/* The two common cases of `a[i]` and `a[i] = v` at the call site (an array that is alive, an int index in range - of an untyped array, or a packed int/float
 * one, a plain number into it); everything else is arrayGet/arraySet above, which decide again - the same results, the same errors. */
FIRE_ALWAYS_INLINE FIRE_FN Value arrayGetQ(Value a, Value i) {
    if (FIRE_LIKELY(a.kind == K_Array && i.kind == K_Int && leafAlive(a))) {
        Arr* arr = arrOf(a);
        if (FIRE_LIKELY((uint64_t)i.i < arr->length)) {
            Value e = arrElemGet(arr, (uint32_t)i.i);
            FIRE_DOM_TAKE(&arr->h, e);
            return e;
        }
    }
    return arrayGet(a, i);
}
FIRE_ALWAYS_INLINE FIRE_FN Value arraySetQ(Value a, Value i, Value v) {
    if (FIRE_LIKELY(a.kind == K_Array && i.kind == K_Int && leafAlive(a))) {
        Arr* arr = arrOf(a);
        if (FIRE_LIKELY((uint64_t)i.i < arr->length)) {
            ArrTyped* ft = arr->typed;
            if (!ft) {
                Value* items = (Value*)((char*)arr + FIRE_HDR(Arr));
                Value old = items[i.i];
                items[i.i] = v;
                FIRE_DOM_STORE(&arr->h, v);
                retainQ(v);
                releaseQ(old);
                return v;
            }
            if (ft->packed && !ft->real && !(ft->flags & (TU_UNIT | TU_DIMONLY | TU_ANY)) && v.unit == 0 && v.wide == 0) {
                if (ft->elem == E_I64 && v.kind == K_Int && (FireInt)v.i != FIRE_INT_UNDEF) { ((FireInt*)ft->data)[i.i] = (FireInt)v.i; return v; }
                if (ft->elem == E_F64 && v.kind == K_Float && !fire_realIsHint(v.f)) { ((Real*)ft->data)[i.i] = v.f; return v; }
            }
        }
    }
    return arraySet(a, i, v);
}

/* ---------------------------------------------------------------------------------------------------------------------
 * `ref` parameters (SPEC 5.4.2): the argument is a pointer to the variable, the field or the element of the caller.
 * A pointer has one of three kinds: K_PtrVar a variable or a field (`unit` = the offset in elements: such a pointer is an "array" with one element), K_PtrByte
 * an element of a byte buffer, K_PtrElem an element of an array (both carry the handle of the buffer or array: see leafPtrV).
 * --------------------------------------------------------------------------------------------------------------------- */
FIRE_FN Value PtrV(Value* p) { Value r; r.kind = K_PtrVar; FIRE_PAD0(r) r.reserved = 0; r.unit = 0; r.p = p; return r; }
FIRE_FN Value BytePtrV(uint8_t* p, const Owned* buf) { return leafPtrV(K_PtrByte, p, buf); }
FIRE_FN Value ElemPtrV(Value* p, const Owned* arr) { return leafPtrV(K_PtrElem, p, arr); }

/* May the pointer be used (dereferenced)? Not outside its range: a pointer to a variable or a field only at offset 0, a pointer into an array or a buffer only
 * inside it - and not when the array or buffer is destroyed. Otherwise the exception is thrown (`err` has the value of the throw) and false is returned. With
 * `#performance` nothing is checked. */
FIRE_FN bool ptrValid(Value p, Value* err) {
#ifdef FIRE_UNCHECKED
    (void)p; (void)err;
    return true;
#else
    if (p.kind == K_PtrVar) {
        if (FIRE_UNLIKELY(FIRE_UNIT_OFFSET(p) != 0)) { *err = indexError("Pointer offset", FIRE_UNIT_OFFSET(p), 1); return false; }
        return true;
    }
    if (p.kind == K_PtrField) {
        if (FIRE_UNLIKELY((int16_t)p.reserved != 0)) { *err = indexError("Pointer offset", (int16_t)p.reserved, 1); return false; }
        return true;
    }
#ifdef FIRE_PTRBOUNDS
    {
        Owned* h;
        int64_t index, length;
        uint32_t slot = ptrSlot(p);
        intptr_t addr = (intptr_t)ptrAddr(p);
#ifdef FIRE_SLOT_DOM
        if (p.kind == K_PtrElem) FIRE_SLOT_TOUCH(slot);   /* (into an array of the shared domain: the read side first, like leafAlive) */
#endif
        if (FIRE_UNLIKELY(slotGenGet(slot) != FIRE_VGEN(p))) {
            Value leaf = Undef();
            leaf.kind = p.kind == K_PtrByte ? K_Buffer : K_Array;
            *err = destroyedError(leaf);
            return false;
        }
        h = slotHdr(slot);
        if (p.kind == K_PtrByte) { Buf* b = (Buf*)h; index = (int64_t)(addr - (intptr_t)b->data); length = b->length; }
        else { Arr* a = (Arr*)h; index = (int64_t)((addr - (intptr_t)arrItems(a)) / (intptr_t)sizeof(Value)); length = a->length; }
        if (FIRE_UNLIKELY((uint64_t)index >= (uint64_t)length)) { *err = indexError("Array index", index, length); return false; }
    }
#else
    (void)err;
#endif
    return true;
#endif
}

FIRE_FN Value ptrRead(Value p) {
    Value err = Undef();   /* (gcc -O2 cannot see that ptrValid sets it when it says false) */
    if (FIRE_UNLIKELY(!isPtr(p))) return kindError("Dereference of a value of type %s which is not a pointer.", p.kind);   /* (the VM's ArgumentException) */
    if (FIRE_UNLIKELY(!ptrValid(p, &err))) return err;
    if (p.kind == K_PtrVar) return *(const Value*)p.p;
    if (p.kind == K_PtrField) { const FireFieldPtr* d = fieldPtrOf(p); return d->raw ? rawGetAt((const char*)p.p, d->raw, d->unit) : *(const Value*)p.p; }
    return p.kind == K_PtrByte ? Int(FIRE_BUF_LD((const uint8_t*)ptrAddr(p))) : *(const Value*)ptrAddr(p);
}

/* `p - q` for two pointers into the same array, buffer, variable or field: the number of elements between them. */
FIRE_FN Value ptrDiff(Value a, Value b) {
    if (a.kind != b.kind || (a.kind == K_PtrVar || a.kind == K_PtrField ? a.p != b.p : (ptrSlot(a) != ptrSlot(b) || FIRE_VGEN(a) != FIRE_VGEN(b))))
        return fireError("ArgumentException", "Pointer difference ('ptr1 - ptr2') needs two pointers into the same array or the same variable.");
    if (a.kind == K_PtrVar) return Int((int64_t)FIRE_UNIT_OFFSET(a) - (int64_t)FIRE_UNIT_OFFSET(b));
    if (a.kind == K_PtrField) return Int((int64_t)(int16_t)a.reserved - (int64_t)(int16_t)b.reserved);
    return Int((int64_t)(((intptr_t)ptrAddr(a) - (intptr_t)ptrAddr(b)) / (a.kind == K_PtrByte ? (intptr_t)1 : (intptr_t)sizeof(Value))));
}

/* `*p = v`: the storage holds a count of what it holds now. */
FIRE_FN void ptrWrite(Value p, Value v) {
    Value err = Undef(), old;   /* (see ptrRead) */
    Value* target;
    if (FIRE_UNLIKELY(!isPtr(p))) { kindError("Assignment through a value of type %s which is not a pointer.", p.kind); return; }
    if (FIRE_UNLIKELY(!ptrValid(p, &err))) return;
    if (p.kind == K_PtrByte) { FIRE_BUF_ST((uint8_t*)ptrAddr(p), (uint8_t)v.i); return; }
    if (p.kind == K_PtrField) {
        /* a field declared `defined`: checked like an assignment to it (undefined, another kind: the ArgumentException) */
        const FireFieldPtr* d = fieldPtrOf(p);
        char what[200];
        if (d->hasUnit) {
            v = adaptUnit(v, d->unit, false, d->declared == K_Float, d->text);
            if (FIRE_UNLIKELY(g_unwind.active)) return;
        }
        snprintf(what, sizeof what, "Field '%s'", d->name);
        v = guardKindNN(v, d->declared, d->unitless != 0, what, d->text);
        if (FIRE_UNLIKELY(v.kind != d->declared)) return;   /* (thrown) */
        if (d->declared == K_Int) v = intProgram(v);
        if (d->raw) { rawSetAt((char*)p.p, d->raw, v); return; }
        *(Value*)p.p = v;   /* (the field holds a number: nothing to count) */
        return;
    }
#ifdef FIRE_ELEMPTRS
    if (p.kind == K_PtrElem && (FIRE_UNCHECKED_OR(slotGenGet(ptrSlot(p)) == FIRE_VGEN(p)))) {
        /* an element of a typed array (unpacked when the pointer was taken): the value is converted like `a[i] = v`, or it is the exception */
        Arr* arr = (Arr*)slotHdr(ptrSlot(p));
        if (FIRE_UNLIKELY(arr->typed != NULL)) {
            bool ok;
            v = arrElemConvert(arr->typed, v, &ok);
            if (!ok) return;
        }
    }
#endif
    target = p.kind == K_PtrVar ? (Value*)p.p : (Value*)ptrAddr(p);
    old = *target;
    *target = v;
    retain(v);
    release(old);
}

/* A call site that passes an address to a method of which not every implementation takes a `ref`: the others get the value. */
FIRE_FN Value derefArg(Value v) { return isPtr(v) ? ptrRead(v) : v; }

/* A `ref` parameter that got a value instead of an address: the catchable ArgumentException (the code checks the unwinding after it, as the VM does). */
FIRE_FN void requireRef(Value v, const char* name) {
    if (FIRE_UNLIKELY(!isPtr(v))) {
        char text[200];
        snprintf(text, sizeof text, "Parameter '%s' is declared 'ref': pass a variable, a field or an array element, not a value.", name);
        fireError("ArgumentException", text);
    }
}

/* `x[i]` as a `ref` argument. */
FIRE_FN Value addressOfIndex(Value a, Value i) {
    if (i.kind == K_Word && (a.kind == K_Array || a.kind == K_Buffer || a.kind == K_String)) i = Int((int64_t)(uint64_t)i.w);   /* (a word as an index: its bits as an int) */
    if (FIRE_UNLIKELY(i.kind != K_Int) && (a.kind == K_Array || a.kind == K_Buffer)) return indexKindError(a, i);
    if (a.kind == K_Array) {
        Arr* arr;
        if (FIRE_UNLIKELY(!leafAlive(a))) return destroyedError(a);
        arr = arrOf(a);
        if ((uint64_t)i.i >= arr->length) return indexError("Array index", i.i, arr->length);
        return ElemPtrV(&arrItems(arr)[i.i], &arr->h);
    }
    if (a.kind == K_Buffer) {
        Buf* b;
        if (FIRE_UNLIKELY(!leafAlive(a))) return destroyedError(a);
        b = bufOf(a);
        if (FIRE_UNLIKELY(b->elem != 1)) return fireError("ArgumentException", "A 'ref' argument 'x[i]' of a word buffer is not possible (only of an array or a byte buffer).");
        if ((uint64_t)i.i >= b->length) return indexError("Array index", i.i, b->length);
        return BytePtrV(&b->data[i.i], &b->h);
    }
    return kindError("A 'ref' argument 'x[i]' expects an array or a byte buffer, not %s.", a.kind);   /* (the VM's ArgumentException) */
}

FIRE_FN Value lengthOf(Value v, bool* ok) {
    *ok = true;
    if (v.kind == K_Array) { if (FIRE_UNLIKELY(!leafAlive(v))) return destroyedError(v); return Int(arrOf(v)->length); }
    if (v.kind == K_String) return Int(strOf(v)->length);
    if (v.kind == K_Buffer) { if (FIRE_UNLIKELY(!leafAlive(v))) return destroyedError(v); return Int(bufOf(v)->length); }
    *ok = false;
    return Undef();
}

/* ---- The bytes of an argument of a native (docs/packages/natives.md, "Bytes as arguments") ------------------------------------------------------
 * A native of a package never takes `bufOf(v)` of an argument unchecked: an array, a string or a number there would be read as a buffer (a crash). */
typedef struct FireBytes { const uint8_t* data; uint32_t length; } FireBytes;
/* (the copy of an array: a temporary of the pool, freed when the scope that called the native is left - like a string it made) */
typedef struct TempBytes { Ref h; uint32_t length; } TempBytes;

/* The bytes that a native READS from an argument (what it sends, writes, hashes, compresses, queues): everything that is bytes - a byte buffer (its own memory,
 * no copy), and an array of ints from 0 to 255 (a plain one or a typed one: a copy made for the call; it stays valid until the scope that called the native is
 * left - a native that keeps the bytes beyond the call copies them, as it does for a buffer). Anything else is the exception: another kind, an element that is
 * no int from 0 to 255 (ArgumentException), a destroyed buffer or array (DestroyedException) - then false, and the native returns at once:
 *     FireBytes b;
 *     if (!bytesArg(data, "Hash.Sha256.Of", &b)) return Undef();
 * `what` names the function in the message ("Hash.Sha256.Of expects bytes ..."). The VM passes the same values (fire_pkg_abi.h), so its texts are the same. */
FIRE_FN bool bytesArg(Value v, const char* what, FireBytes* out) {
    char text[240];
    out->data = NULL;
    out->length = 0;
    if (FIRE_LIKELY(v.kind == K_Buffer)) {
        Buf* b;
        if (FIRE_UNLIKELY(!leafAlive(v))) { destroyedError(v); return false; }
        b = bufOf(v);
        if (FIRE_UNLIKELY(b->elem != 1)) {
            /* a buffer of machine words is no bytes (its size depends on the target): the program says what it means (SPEC 8.10) */
            snprintf(text, sizeof text, "%s expects bytes (a byte buffer or an array of ints from 0 to 255), not a word buffer.", what);
            fireError("ArgumentException", text);
            return false;
        }
        out->data = b->data;
        out->length = b->length;
        return true;
    }
    if (v.kind == K_Array) {
        Arr* a;
        TempBytes* t;
        uint8_t* bytes;
        uint32_t i;
        if (FIRE_UNLIKELY(!leafAlive(v))) { destroyedError(v); return false; }
        a = arrOf(v);
        t = (TempBytes*)fire_malloc(sizeof(TempBytes) + (size_t)a->length + 1);
        if (FIRE_UNLIKELY(!t)) allocFailed();
        bytes = (uint8_t*)(t + 1);
        for (i = 0; i < a->length; i++) {
            Value e = arrElemGet(a, i);
            if (FIRE_UNLIKELY(e.kind != K_Int || e.i < 0 || e.i > 255)) {
                free(t);
                if (e.kind == K_Int) snprintf(text, sizeof text, "%s: element %u of the array is %lld - a byte is an int from 0 to 255.", what, (unsigned)i, (long long)e.i);
                else if (e.kind == K_Undefined) snprintf(text, sizeof text, "%s: element %u of the array is undefined, not an int from 0 to 255.", what, (unsigned)i);
                else snprintf(text, sizeof text, "%s: element %u of the array is a %s, not an int from 0 to 255.", what, (unsigned)i, coerceKindName(e.kind));
                fireError("ArgumentException", text);
                return false;
            }
            bytes[i] = (uint8_t)e.i;
        }
        t->h.type = R_Bytes;
        t->length = a->length;
        registerTemp(&t->h, NULL);
        out->data = bytes;
        out->length = a->length;
        return true;
    }
    snprintf(text, sizeof text, "%s expects bytes (a byte buffer or an array of ints from 0 to 255), not %s.", what, v.kind == K_Undefined ? "undefined" : coerceKindName(v.kind));
    fireError("ArgumentException", text);
    return false;
}

/* The byte buffer that a native FILLS (what it reads, receives, decodes into - or changes in place): only a real buffer (`new byte[n]`); an array is an
 * ArgumentException (it would be filled in a copy that nobody sees), so is every other kind, a destroyed buffer a DestroyedException - then NULL, and the
 * native returns at once. */
FIRE_FN Buf* bufferArg(Value v, const char* what) {
    char text[240];
    if (FIRE_LIKELY(v.kind == K_Buffer)) {
        if (FIRE_UNLIKELY(!leafAlive(v))) { destroyedError(v); return NULL; }
        if (FIRE_UNLIKELY(bufOf(v)->elem != 1)) {
            snprintf(text, sizeof text, "%s expects a byte buffer (new byte[n]), not a word buffer.", what);
            fireError("ArgumentException", text);
            return NULL;
        }
        return bufOf(v);
    }
    if (v.kind == K_Array) snprintf(text, sizeof text, "%s expects a byte buffer (new byte[n]), not an array.", what);
    else snprintf(text, sizeof text, "%s expects a byte buffer (new byte[n]), not %s.", what, v.kind == K_Undefined ? "undefined" : coerceKindName(v.kind));
    fireError("ArgumentException", text);
    return NULL;
}

/* The machine words that a native READS from an argument (SPEC 8.10, docs/packages/natives.md): a buffer of words (`word a[]`, `new word[n]`: its own memory,
 * FIRE_WORD_BITS wide, no copy), or an array of ints and words (each cut to the width; a copy that stays valid until the scope that called the native is
 * left). Anything else - a byte buffer too - is the ArgumentException (an element that is no int or word as well), a destroyed one the DestroyedException:
 * then false, and the native returns at once:
 *     FireWords w;
 *     if (!wordsArg(data, "Pkg.Sum", &w)) return Undef();
 *     for (i = 0; i < w.length; i++) total += w.data[i];
 * The words of a buffer can also be written in place (`(FireWord*)w.data`) when the argument is a buffer - an array's copy goes nowhere. */
typedef struct FireWords { const FireWord* data; uint32_t length; } FireWords;
FIRE_FN bool wordsArg(Value v, const char* what, FireWords* out) {
    char text[240];
    out->data = NULL;
    out->length = 0;
    if (FIRE_LIKELY(v.kind == K_Buffer)) {
        Buf* b;
        if (FIRE_UNLIKELY(!leafAlive(v))) { destroyedError(v); return false; }
        b = bufOf(v);
        if (FIRE_UNLIKELY(b->elem == 1)) {
            snprintf(text, sizeof text, "%s expects words (a word buffer or an array of ints), not a byte buffer.", what);
            fireError("ArgumentException", text);
            return false;
        }
        if (FIRE_UNLIKELY(b->elem != sizeof(FireWord))) {
            /* (the VM running a program with narrower words: its words, widened - a copy, as for an array) */
            TempBytes* t;
            FireWord* words;
            size_t head = (sizeof(TempBytes) + 7u) & ~(size_t)7u;
            uint32_t i;
            t = (TempBytes*)fire_malloc(blockSize(head + 1, b->length, sizeof(FireWord)));
            if (FIRE_UNLIKELY(!t)) allocFailed();
            words = (FireWord*)(void*)((uint8_t*)t + head);
            for (i = 0; i < b->length; i++) words[i] = (FireWord)bufWordGet(b, i);
            t->h.type = R_Bytes;
            t->length = b->length;
            registerTemp(&t->h, NULL);
            out->data = words;
            out->length = b->length;
            return true;
        }
        out->data = bufWords(b);
        out->length = b->length;
        return true;
    }
    if (v.kind == K_Array) {
        Arr* a;
        TempBytes* t;
        FireWord* words;
        size_t head = (sizeof(TempBytes) + 7u) & ~(size_t)7u;
        uint32_t i;
        if (FIRE_UNLIKELY(!leafAlive(v))) { destroyedError(v); return false; }
        a = arrOf(v);
        t = (TempBytes*)fire_malloc(blockSize(head + 1, a->length, sizeof(FireWord)));
        if (FIRE_UNLIKELY(!t)) allocFailed();
        words = (FireWord*)(void*)((uint8_t*)t + head);
        for (i = 0; i < a->length; i++) {
            Value e = arrElemGet(a, i);
            if (FIRE_UNLIKELY(e.kind != K_Int && e.kind != K_Word)) {
                free(t);
                if (e.kind == K_Undefined) snprintf(text, sizeof text, "%s: element %u of the array is undefined, not an int or a word.", what, (unsigned)i);
                else snprintf(text, sizeof text, "%s: element %u of the array is a %s, not an int or a word.", what, (unsigned)i, coerceKindName(e.kind));
                fireError("ArgumentException", text);
                return false;
            }
            words[i] = e.kind == K_Word ? (FireWord)e.w : (FireWord)(uint64_t)(int64_t)e.i;
        }
        t->h.type = R_Bytes;
        t->length = a->length;
        registerTemp(&t->h, NULL);
        out->data = words;
        out->length = a->length;
        return true;
    }
    snprintf(text, sizeof text, "%s expects words (a word buffer or an array of ints), not %s.", what, v.kind == K_Undefined ? "undefined" : coerceKindName(v.kind));
    fireError("ArgumentException", text);
    return false;
}

FIRE_FN Value newArray(Value size, OwnList* list) {
    if (size.kind == K_Word) size = Int((int64_t)size.w);   /* (a word as a size: its bits as an int, like the VM) */
    if (FIRE_UNLIKELY(size.kind == K_Int && size.i < 0)) return sizeError(size.i, false);
    if (FIRE_UNLIKELY(size.kind != K_Int)) return kindError("An array size must be an int, not %s.", size.kind);   /* (the VM's ArgumentException, OpNewArray) */
    if (size.i > 0x7FFFFFFF) return sizeTooLarge(size.i, false);
    { Arr* a = allocArrOr((uint32_t)size.i, list, true); return a ? ArrV(a) : fire_oomThrow(); }
}

/* ---- The conversions of strings, chars, bytes and buffers (SPEC 8.10) -------------------------------------------------- */
/* (false: not a width - the ArgumentException is thrown) */
FIRE_FN bool checkCharWidth(Value width) {
    if (FIRE_UNLIKELY(width.kind != K_Int || width.i < 1 || width.i > 4)) { fireError("ArgumentException", "Invalid character width (allowed: 1-4 bytes per character)."); return false; }
    return true;
}
FIRE_FN void writeCodeUnit(uint8_t* dest, uint32_t value, int width, bool little) {
    int b;
    for (b = 0; b < width; b++) dest[b] = (uint8_t)((value >> (little ? b * 8 : (width - 1 - b) * 8)) & 0xFF);
}
FIRE_FN uint32_t readCodeUnit(const uint8_t* src, int width, bool little) {
    uint32_t v = 0;
    int b;
    for (b = 0; b < width; b++) v |= (uint32_t)src[b] << (little ? b * 8 : (width - 1 - b) * 8);
    return v & 0xFFFF;   /* a char is one 16-bit code unit */
}
/* `string.ToBytes()`: one byte per character (the lowest byte). */
FIRE_FN Value strToBytes(Value text, OwnList* list) {
    const Str* s = strOf(text);
    Buf* b = allocBuf(s->length, list);
    uint32_t i;
    for (i = 0; i < s->length; i++) b->data[i] = (uint8_t)s->data[i];
    return BufV(b);
}
/* `string.ToUnicode(width)` */
FIRE_FN Value strToUnicode(Value text, Value width, OwnList* list) {
    const Str* s;
    Buf* b;
    uint32_t i;
    if (!checkCharWidth(width)) return Undef();
    s = strOf(text);
    if (FIRE_UNLIKELY((uint64_t)s->length * (uint64_t)width.i > 0x7FFFFFFFu)) return sizeTooLarge((int64_t)s->length * width.i, true);
    b = allocBuf(s->length * (uint32_t)width.i, list);
    for (i = 0; i < s->length; i++) writeCodeUnit(b->data + i * (uint32_t)width.i, s->data[i], (int)width.i, b->little);
    return BufV(b);
}
/* `char.ToUnicode(width)` */
FIRE_FN Value charToUnicode(Value c, Value width, OwnList* list) {
    Buf* b;
    if (!checkCharWidth(width)) return Undef();
    b = allocBuf((uint32_t)width.i, list);
    writeCodeUnit(b->data, (uint32_t)c.i, (int)width.i, b->little);
    return BufV(b);
}
FIRE_FN Value charToByte(Value c) { return Int((uint8_t)c.i); }
FIRE_FN Value byteToChar(Value v) { return Char((uint8_t)v.i); }
/* `buffer.ToString()`: one character per byte. */
FIRE_FN Value bufToString(Value v, OwnList* list) {
    Buf* b;
    Str* r;
    fire_char16* d;
    uint32_t i;
    if (!ownedOf(v)) return destroyedError(v);
    b = bufOf(v);
    r = allocStr((uint32_t)bufSize(b), list);   /* (a word buffer: all its bytes) */
    d = strChars(r);
    for (i = 0; i < (uint32_t)bufSize(b); i++) d[i] = b->data[i];
    return StrV(r);
}
/* `buffer.ToUnicode(width)` */
FIRE_FN Value bufToUnicode(Value v, Value width, OwnList* list) {
    Buf* b;
    uint32_t count, i;
    Str* r;
    fire_char16* d;
    if (!ownedOf(v)) return destroyedError(v);
    if (!checkCharWidth(width)) return Undef();
    b = bufOf(v);
    if (FIRE_UNLIKELY((uint32_t)bufSize(b) % (uint32_t)width.i != 0)) return fireError("ArgumentException", "The buffer size is not a multiple of the character width.");
    count = (uint32_t)bufSize(b) / (uint32_t)width.i;
    r = allocStr(count, list);
    d = strChars(r);
    for (i = 0; i < count; i++) d[i] = (fire_char16)readCodeUnit(b->data + i * (uint32_t)width.i, (int)width.i, b->little);
    return StrV(r);
}
/* `buffer.ToUnicodeChar(width)`: the first `width` bytes as one character. */
FIRE_FN Value bufToUnicodeChar(Value v, Value width) {
    Buf* b;
    if (!ownedOf(v)) return destroyedError(v);
    if (!checkCharWidth(width)) return Undef();
    b = bufOf(v);
    if (FIRE_UNLIKELY((uint32_t)bufSize(b) < (uint32_t)width.i)) return fireError("ArgumentException", "The buffer is too small for the character width.");
    return Char(readCodeUnit(b->data, (int)width.i, b->little));
}
/* `buffer.ToLittleEndian()` / `ToBigEndian()`: a copy, mirrored as one block when the order differs. A buffer of words: a byte buffer with each word in that
 * order (the words stay where they are: their serialized form). */
FIRE_FN Value bufToEndian(Value v, bool little, OwnList* list) {
    Buf* b;
    Buf* c;
    uint32_t i, n, e;
    if (!ownedOf(v)) return destroyedError(v);
    b = bufOf(v);
    n = (uint32_t)bufSize(b);
    e = b->elem;
    c = allocBuf(n, list);
    if ((b->little != 0) == little) dataCopy(c->data, b->data, n);
    else if (e > 1) { for (i = 0; i < n; i++) c->data[i] = b->data[(i / e) * e + (e - 1 - i % e)]; }
    else for (i = 0; i < n; i++) c->data[i] = b->data[n - 1 - i];
    c->little = little ? 1 : 0;
    return BufV(c);
}

/* The typed reads and writes and the fast operations of a byte buffer (fire.Standard.BufferMethods, the same rules): `buffer.ReadInt16(at[, little])`,
 * `WriteFloat32(at, x[, little])` in the byte order of the buffer or the one given, `Fill`, `CopyTo`, `Slice`, `IndexOf`, `Compare`. Not for a buffer of words.
 * The kinds: 0 int8, 1 uint8, 2 int16, 3 uint16, 4 int32, 5 uint32, 6 int64, 7 float16, 8 float32, 9 float64. */
static const uint8_t g_bufKindSize[10] = {1, 1, 2, 2, 4, 4, 8, 2, 4, 8};
static const char* const g_bufReadNames[10] = {"ReadInt8", "ReadUInt8", "ReadInt16", "ReadUInt16", "ReadInt32", "ReadUInt32", "ReadInt64", "ReadFloat16", "ReadFloat32", "ReadFloat64"};
static const char* const g_bufWriteNames[10] = {"WriteInt8", "WriteUInt8", "WriteInt16", "WriteUInt16", "WriteInt32", "WriteUInt32", "WriteInt64", "WriteFloat16", "WriteFloat32", "WriteFloat64"};
FIRE_FN Value fire_bufArgError(const char* name, const char* what, Value v) {
    char text[200];
    snprintf(text, sizeof text, "buffer.%s expects %s, not a value of type '%s'.", name, what, kindName(v));
    return fireError("ArgumentException", text);
}
/* (a byte buffer that lives; else the error, in *err) */
FIRE_FN Buf* fire_plainBuf(Value v, const char* name, Value* err) {
    Buf* b;
    char text[160];
    if (!ownedOf(v)) { *err = destroyedError(v); return NULL; }
    b = bufOf(v);
    if (b->elem != 1) { snprintf(text, sizeof text, "buffer.%s works on bytes, not a word buffer.", name); *err = fireError("ArgumentException", text); return NULL; }
    return b;
}
/* (the byte order of an access: true little endian - the one given, else the buffer's) */
FIRE_FN bool fire_bufOrder(Buf* b, Value order, const char* name, Value* err) {
    if (order.kind == K_Undefined) return b->little != 0;
    if (order.kind != K_Bool) { *err = fire_bufArgError(name, "a bool for the byte order (true: little endian)", order); return false; }
    return order.i != 0;
}
FIRE_FN Value bufRead(Value v, int kind, Value at, Value order) {
    const char* name = g_bufReadNames[kind];
    Value err = Undef();
    Buf* b = fire_plainBuf(v, name, &err);
    int size = g_bufKindSize[kind], i;
    bool little;
    uint64_t raw = 0;
    uint32_t n;
    if (!b) return err;
    if (at.kind != K_Int) return fire_bufArgError(name, "an int position", at);
    little = fire_bufOrder(b, order, name, &err);
    if (order.kind != K_Undefined && order.kind != K_Bool) return err;
    n = (uint32_t)bufSize(b);
    if (at.i < 0 || at.i > (int64_t)n - size) return indexError("Buffer index", at.i, (int64_t)n);
    for (i = 0; i < size; i++) raw |= (uint64_t)b->data[(uint32_t)at.i + (uint32_t)(little ? i : size - 1 - i)] << (8 * i);
    switch (kind) {
        case 0: return IntNative((int64_t)(int8_t)(uint8_t)raw);
        case 2: return IntNative((int64_t)(int16_t)(uint16_t)raw);
        case 4: return IntNative((int64_t)(int32_t)(uint32_t)raw);
        case 7: return Float((Real)halfValue((uint16_t)raw));
        case 8: return Float((Real)fire_bitsFloat((uint32_t)raw));
        case 9: return Float((Real)fire_bitsDouble(raw));
        default: return IntNative((int64_t)raw);
    }
}
FIRE_FN Value bufWrite(Value v, int kind, Value at, Value x, Value order) {
    const char* name = g_bufWriteNames[kind];
    Value err = Undef();
    Buf* b = fire_plainBuf(v, name, &err);
    int size = g_bufKindSize[kind], i;
    bool little;
    uint64_t raw;
    uint32_t n;
    char text[200];
    if (!b) return err;
    if (at.kind != K_Int) return fire_bufArgError(name, "an int position", at);
    little = fire_bufOrder(b, order, name, &err);
    if (order.kind != K_Undefined && order.kind != K_Bool) return err;
    if (kind >= 7) {
        double d;
        if (x.kind != K_Int && x.kind != K_Float) return fire_bufArgError(name, "a number", x);
        if (x.unit != 0) { snprintf(text, sizeof text, "buffer.%s expects a number without a unit, not one in '%s'.", name, g_ud[x.unit].name); return fireError("ArgumentException", text); }
        d = x.kind == K_Int ? (double)x.i : (double)x.f;
        raw = kind == 7 ? (uint64_t)halfBits(d) : kind == 8 ? (uint64_t)fire_floatBits(d) : fire_doubleBits(d);
    } else {
        if (x.kind != K_Int && x.kind != K_Word) return fire_bufArgError(name, "an int", x);
        if (x.kind == K_Int && x.unit != 0) { snprintf(text, sizeof text, "buffer.%s expects a number without a unit, not one in '%s'.", name, g_ud[x.unit].name); return fireError("ArgumentException", text); }
        raw = x.kind == K_Word ? (uint64_t)x.w : (uint64_t)x.i;
    }
    n = (uint32_t)bufSize(b);
    if (at.i < 0 || at.i > (int64_t)n - size) return indexError("Buffer index", at.i, (int64_t)n);
    for (i = 0; i < size; i++) b->data[(uint32_t)at.i + (uint32_t)(little ? i : size - 1 - i)] = (uint8_t)(raw >> (8 * i));
    return Undef();
}
/* (start .. start+count inside the buffer of n bytes; else the IndexOutOfBoundsException) */
FIRE_FN bool fire_bufSpan(Value start, Value count, uint32_t n, const char* name, Value* err) {
    if (start.kind != K_Int) { *err = fire_bufArgError(name, "an int start", start); return false; }
    if (count.kind != K_Int) { *err = fire_bufArgError(name, "an int count", count); return false; }
    if (start.i < 0 || start.i > (int64_t)n) { *err = indexError("Buffer index", start.i, (int64_t)n); return false; }
    if (count.i < 0 || count.i > (int64_t)n - start.i) { *err = indexError("Buffer index", start.i + count.i, (int64_t)n); return false; }
    return true;
}
FIRE_FN Value bufFill(Value v, Value x, Value start, Value count) {
    Value err = Undef();
    Buf* b = fire_plainBuf(v, "Fill", &err);
    uint32_t n, i, from;
    if (!b) return err;
    if (x.kind != K_Int) return fire_bufArgError("Fill", "an int value", x);
    n = (uint32_t)bufSize(b);
    if (start.kind == K_Undefined) { start = Int(0); count = Int((int64_t)n); }
    if (!fire_bufSpan(start, count, n, "Fill", &err)) return err;
    from = (uint32_t)start.i;
#ifdef FIRE_CC_COPY
    for (i = 0; i < (uint32_t)count.i; i++) b->data[from + i] = (uint8_t)x.i;
#else
    (void)i;
    memset(b->data + from, (int)(uint8_t)x.i, (size_t)count.i);
#endif
    return Undef();
}
FIRE_FN Value bufCopyTo(Value v, Value target, Value targetAt, Value start, Value count) {
    Value err = Undef();
    Buf* b = fire_plainBuf(v, "CopyTo", &err);
    Buf* t;
    uint32_t n, i, from, to, len;
    if (!b) return err;
    if (target.kind != K_Buffer) return fire_bufArgError("CopyTo", "a byte buffer to copy into", target);
    t = fire_plainBuf(target, "CopyTo", &err);
    if (!t) return err;
    n = (uint32_t)bufSize(b);
    if (start.kind == K_Undefined) { start = Int(0); count = Int((int64_t)n); }
    if (!fire_bufSpan(start, count, n, "CopyTo", &err)) return err;
    if (!fire_bufSpan(targetAt, count, (uint32_t)bufSize(t), "CopyTo", &err)) return err;
    from = (uint32_t)start.i; to = (uint32_t)targetAt.i; len = (uint32_t)count.i;
#ifdef FIRE_CC_COPY
    /* (overlapping parts of the same buffer: copied as if through a copy) */
    if (t->data + to > b->data + from) { for (i = len; i > 0; i--) t->data[to + i - 1] = b->data[from + i - 1]; }
    else for (i = 0; i < len; i++) t->data[to + i] = b->data[from + i];
#else
    (void)i;
    memmove(t->data + to, b->data + from, (size_t)len);
#endif
    return Undef();
}
FIRE_FN Value bufSlice(Value v, Value start, Value count, OwnList* list) {
    Value err = Undef();
    Buf* b = fire_plainBuf(v, "Slice", &err);
    Buf* c;
    uint32_t n;
    if (!b) return err;
    n = (uint32_t)bufSize(b);
    if (start.kind != K_Int) return fire_bufArgError("Slice", "an int start", start);
    if (count.kind == K_Undefined) count = Int((int64_t)n - start.i);
    if (!fire_bufSpan(start, count, n, "Slice", &err)) return err;
    c = allocBuf((uint32_t)count.i, list);
    if (count.i) dataCopy(c->data, b->data + (uint32_t)start.i, (uint32_t)count.i);
    c->little = b->little;
    return BufV(c);
}
FIRE_FN Value bufIndexOf(Value v, Value x, Value start) {
    Value err = Undef();
    Buf* b = fire_plainBuf(v, "IndexOf", &err);
    Buf* needle;
    uint32_t n, i, j, m;
    if (!b) return err;
    n = (uint32_t)bufSize(b);
    if (start.kind == K_Undefined) start = Int(0);
    if (start.kind != K_Int) return fire_bufArgError("IndexOf", "an int start", start);
    if (start.i < 0 || start.i > (int64_t)n) return indexError("Buffer index", start.i, (int64_t)n);
    if (x.kind == K_Buffer) {
        needle = fire_plainBuf(x, "IndexOf", &err);
        if (!needle) return err;
        m = (uint32_t)bufSize(needle);
        if (m == 0) return Int(start.i);
        for (i = (uint32_t)start.i; m <= n && i <= n - m; i++) {
            for (j = 0; j < m && b->data[i + j] == needle->data[j]; j++) { }
            if (j == m) return Int((int64_t)i);
        }
        return Int(-1);
    }
    if (x.kind != K_Int) return fire_bufArgError("IndexOf", "a byte (an int) or a byte buffer", x);
    if (x.i < 0 || x.i > 255) return Int(-1);
    for (i = (uint32_t)start.i; i < n; i++) if (b->data[i] == (uint8_t)x.i) return Int((int64_t)i);
    return Int(-1);
}
FIRE_FN Value bufCompare(Value v, Value other) {
    Value err = Undef();
    Buf* b = fire_plainBuf(v, "Compare", &err);
    Buf* o;
    uint32_t n, m, i;
    if (!b) return err;
    if (other.kind != K_Buffer) return fire_bufArgError("Compare", "a byte buffer", other);
    o = fire_plainBuf(other, "Compare", &err);
    if (!o) return err;
    n = (uint32_t)bufSize(b); m = (uint32_t)bufSize(o);
    for (i = 0; i < n && i < m; i++) if (b->data[i] != o->data[i]) return Int(b->data[i] < o->data[i] ? -1 : 1);
    return Int(n < m ? -1 : n > m ? 1 : 0);
}
/* (the names of these methods: fire_builtinHas) */
FIRE_FN bool fire_bufMethodName(const char* name) {
    int k;
    for (k = 0; k < 10; k++) if (!strcmp(name, g_bufReadNames[k]) || !strcmp(name, g_bufWriteNames[k])) return true;
    return !strcmp(name, "Fill") || !strcmp(name, "CopyTo") || !strcmp(name, "Slice") || !strcmp(name, "IndexOf") || !strcmp(name, "Compare");
}

FIRE_FN Value newBuffer(Value size, OwnList* list) {
    if (size.kind == K_Word) size = Int((int64_t)size.w);   /* (a word as a size: its bits as an int, like the VM) */
    if (FIRE_UNLIKELY(size.kind == K_Int && size.i < 0)) return sizeError(size.i, true);
    if (FIRE_UNLIKELY(size.kind != K_Int)) return kindError("A byte buffer size must be an int, not %s.", size.kind);   /* (the VM's ArgumentException, MakeBuffer) */
    if (size.i > 0x7FFFFFFF) return sizeTooLarge(size.i, true);
    { Buf* b = allocBufOr((uint32_t)size.i, 1, list, true); return b ? BufV(b) : fire_oomThrow(); }
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Ownership of arrays and buffers (SPEC 2.5): inner arrays, Take..., delete
 * --------------------------------------------------------------------------------------------------------------------- */

FIRE_FN OwnList* newPartsList(Owned* holder) {
    OwnList* parts = (OwnList*)fire_malloc(sizeof(OwnList));
    if (FIRE_UNLIKELY(!parts)) allocFailed();
    ownListInit(parts, 0, holder);
    return parts;
}

FIRE_FN void fillJagged(Arr* arr, const int64_t* sizes, int ranks, int level, OwnList* parts) {
    uint32_t i;
    for (i = 0; i < arr->length; i++) {
        Arr* inner = allocArr((uint32_t)sizes[level], parts);
        arrItems(arr)[i] = ArrV(inner);
        if (level + 1 < ranks) fillJagged(inner, sizes, ranks, level + 1, parts);
    }
}

/* `new T[a][b]...`: the inner arrays belong to the outer one. */
FIRE_FN Value newJagged(const int64_t* sizes, int ranks, OwnList* list) {
    Arr* outer;
    int i;
    for (i = 0; i < ranks; i++)
        if (FIRE_UNLIKELY(sizes[i] < 0)) return sizeError(sizes[i], false);
    for (i = 0; i < ranks; i++)
        if (sizes[i] > 0x7FFFFFFF) return sizeTooLarge(sizes[i], false);
    outer = allocArrOr((uint32_t)sizes[0], list, true);
    if (!outer) return fire_oomThrow();
    if (ranks > 1 && outer->length > 0) {
        outer->parts = newPartsList(&outer->h);
        fillJagged(outer, sizes, ranks, 1, outer->parts);
    }
    return ArrV(outer);
}

/* `new T[a][b]...` with the sizes as values: one that is no int (from `any`) is the VM's catchable ArgumentException - the last one first, as the VM takes
 * them off its stack. */
FIRE_FN Value newJaggedV(const Value* sizes, int ranks, OwnList* list) {
    int64_t n[16] = { 0 };
    int i;
    for (i = ranks - 1; i >= 0; i--)
        if (FIRE_UNLIKELY(sizes[i].kind != K_Int && sizes[i].kind != K_Word)) return kindError("An array size must be an int, not %s.", sizes[i].kind);
    if (ranks > 16) fatal("An array with more than 16 dimensions.");
    for (i = 0; i < ranks; i++) n[i] = sizes[i].kind == K_Word ? (int64_t)sizes[i].w : sizes[i].i;   /* (a word: its bits as an int, like the VM) */
    return newJagged(n, ranks, list);
}

/* An array that was made inside the expression of its outer array (`[[1, 2], [3]]`) belongs to it now. */
FIRE_FN void attachPart(Value outer, Value inner) {
    Owned* o = ownedOf(inner);
    Arr* arr;
    if (!o) return;
    arr = arrOf(outer);
    if (o->owner) ownUnlink(o);
    if (!arr->parts) arr->parts = newPartsList(&arr->h);
    ownLink(arr->parts, o);
}

/* A violation of the ownership rules (SPEC 2.2) is a catchable exception of the standard library, the VM's (OwnershipException.FireClass): the
 * DestroyedException for `Take...` of a destroyed value, else the ArgumentException - thrown before anything moves, so the tree of owners stays as it was. */
FIRE_COLD FIRE_FN void ownError(const char* text) { fireError("ArgumentException", text); }
/* (the word for the kind of an owned value in a text: "object", "array", "buffer", "lambda") */
FIRE_FN const char* ownKindName(int okind) { return okind == O_Object ? "object" : okind == O_Array ? "array" : okind == O_Buffer ? "buffer" : "lambda"; }
FIRE_COLD FIRE_FN void ownDestroyedError(const char* kind) {
    char text[80];
    snprintf(text, sizeof text, "A destroyed %s cannot change its owner.", kind);
#ifdef FIRE_EXCEPTIONS
    throwValue(makeDestroyedError(fire_asciiMessage(text)));   /* (like destroyedError: the class is there whenever there are exceptions) */
#else
    fatalException("DestroyedException", text);
#endif
}
/* Is `o` the holder `x` or one of its owners up the chain - would `o` become an owner of itself? */
FIRE_FN bool ownCycle(const Owned* o, const Owned* x) {
    while (x) {
        OwnList* l;
        if (x == o) return true;
        l = x->owner;
        if (!l) break;
        x = l->holder;
    }
    return false;
}

/* Gives an object, array or buffer to the object `target` (TakeTo, a direct field assignment): when the target is already being destroyed the value goes with
 * it at once (SPEC 2.2); an object or array must not become an owner of itself or of its owners (the ArgumentException - `take`: `takeText`, else the
 * text of TakeTo; nothing moves). False then. */
FIRE_FN bool takeToObjectT(Owned* o, Obj* target, bool take) {
    if (target->h.flags & 1) {
        if (o->owner) ownUnlink(o);
        if (o->okind == O_Object) destroy((Obj*)o); else destroyLeaf(o);
        return true;
    }
    if ((o->okind == O_Object || o->okind == O_Array) && ownCycle(o, &target->h)) {
        char text[160];
        if (take) snprintf(text, sizeof text, "take: cycle detected - the holder is already owned (directly or transitively) by this %s.", ownKindName(o->okind));
        else snprintf(text, sizeof text, "TakeTo: cycle detected - the target object is already owned (directly or transitively) by this %s.", ownKindName(o->okind));
        ownError(text);
        return false;
    }
    if (o->owner) ownUnlink(o);
    ownLink(objOwned(target), o);
    return true;
}
FIRE_FN void takeToObject(Owned* o, Obj* target) { (void)takeToObjectT(o, target, false); }

/* `object is from owner` / `object is under owner` (SPEC 6): the owner of the object is that object - directly, or anywhere up the chain. */
FIRE_FN bool isFrom(Value operand, Value owner, bool transitive) {
    Owned* target;
    Owned* self;
    OwnList* l;
    if (FIRE_UNLIKELY(owner.kind != K_Class)) { kindError("'is from'/'is under' (owner expression) on a value of type %s which is not an object.", owner.kind); return false; }
    if (FIRE_UNLIKELY(!leafAlive(owner))) return false;
    self = ownedOf(operand);   /* (an object, an array, a buffer, a lambda; a value type belongs to nothing) */
    if (FIRE_UNLIKELY(!self)) return false;   /* (a destroyed object owns nothing and belongs to nothing, like in the VM) */
    target = &asObj(owner)->h;
    for (l = self->owner; l; l = l->holder->owner) {
        if (l->holder == target) return true;
        if (!transitive || !l->holder) return false;
    }
    return false;
}

/* `obj.field = <fresh value>`: the value belongs to the object - when it is still in the hands of this function (it has no owner or is in one of the
 * function's scopes `lists`); something that belongs to others (an object, the caller) stays where it is (SPEC 2.1). The generator passes the scopes as a
 * compound literal: ownValueN(o, v, (OwnList* const[]){&s0, &s1}, 2). */
FIRE_FN Value ownValueN(Value owner, Value v, OwnList* const* lists, int n) {
    Owned* o = ownedOf(v);
    if (o) {
        bool mine = !o->owner;
        int i;
        for (i = 0; i < n && !mine; i++) if (o->owner == lists[i]) mine = true;
        if (mine) takeToObject(o, asObj(owner));
    }
    return v;
}
/* (the frequent case: the scopes are one list) */
FIRE_FN Value ownValue1(Value owner, Value v, OwnList* list) { return ownValueN(owner, v, &list, 1); }

/* `x = value` with a variable of an outer scope: what belongs to the inner scope `from` moves to the function scope `to` (SPEC 2.1) - never out of the
 * function. */
FIRE_FN void hoistFrom(Value v, OwnList* from, OwnList* to) {
    Owned* o = ownedOf(v);
    if (o && o->owner == from) { ownUnlink(o); ownLink(to, o); }
}

#define AL_MARK 0xFFFFFFFEu   /* an argument list (`mark` of a scope is the height of the temporary pool) */

/* `take x` (SPEC 2.2): false - and a DestroyedException - for a dead object, array or buffer; anything else (numbers, strings, ...) has no owner and is let
 * through. */
#ifdef FIRE_THREADS
FIRE_FN bool lentTakeOk(Value v);
#endif
FIRE_FN bool takeAlive(Value v) {
    if ((v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer) && !leafAlive(v)) { destroyedError(v); return false; }
#ifdef FIRE_THREADS
    if (FIRE_UNLIKELY(!lentTakeOk(v))) {
        accessDenied("A lent record belongs to the thread that sent it: 'take' is for its owner - 'copy r' makes one of your own.");
        return false;
    }
#endif
    return true;
}

/* `take x` into a scope or into the parts of an array (`list`): unconditional, whoever owned the value before; the ownership stays a tree. */
FIRE_FN void takeToList(Value v, OwnList* list) {
    Owned* o = ownedOf(v);
    if (!o || o->owner == list) return;
    if (ownCycle(o, list->holder)) {   /* (the VM's ArgumentException - nothing moves) */
        char text[160];
        snprintf(text, sizeof text, "take: cycle detected - the holder is already owned (directly or transitively) by this %s.", ownKindName(o->okind));
        ownError(text);
        return;
    }
    if (o->owner) ownUnlink(o);
    ownLink(list, o);
}

/* `holder.field = take x` and `array[i] = take x`: the object (or the array) owns the value from now on. */
/* `o.f = take x` (TakeToObject) where `o` is no object (through `any`): the VM's ArgumentException, before anything else of the take. */
FIRE_COLD FIRE_FN void takeHolderError(Value holder) { kindError("take on a value of type %s which is not an object.", holder.kind); }
FIRE_FN void takeToHolder(Value holder, Value v) {
    Owned* o = ownedOf(v);
    Owned* h = ownedOf(holder);
    Arr* a;
    if (!h || h->okind == O_Buffer || h->okind == O_Lambda) return;   /* (no holder - `n[0] = take x` of a number: the store that follows is the VM's error) */
    if (!o) return;
#ifdef FIRE_THREADS
    /* (a fire thread takes it for an object or array of the main program's globals: the store moves it there - rule 10, toMainHolder) */
    if (FIRE_UNLIKELY(g_isThread) && (h->flags & 64)) { g_pendingTake = o; return; }   /* (64: F_SHARED) */
#endif
    if (h->okind == O_Object) { (void)takeToObjectT(o, (Obj*)h, true); return; }
    a = (Arr*)h;
    if (!a->parts) a->parts = newPartsList(&a->h);
    takeToList(v, a->parts);
}

/* `f(take x)`: x belongs to the callee, whoever owned it before: it travels in the argument list `al` of the call (see `reownArg`). */
FIRE_FN void takeArg(Value v, OwnList* from, OwnList* al) {
    Owned* o = ownedOf(v);
    if (o) { if (o->owner) ownUnlink(o); ownLink(al, o); }
    al->parent = from;
    al->mark = AL_MARK;
}

/* `f(g())`: the result of a call passed straight on belongs to the callee, not to the caller (SPEC 2.1). The generated code lets the value travel in the
 * argument list `al` of the call and destroys what is left in it afterwards (the callee has moved, stored or returned what it wants to keep). */
FIRE_FN OwnList* scopeListOf(const Owned* o);
FIRE_FN void reownArg(Value v, OwnList* from, OwnList* al) {
    Owned* o = ownedOf(v);
    if (o && scopeListOf(o) == from) { ownUnlink(o); ownLink(al, o); }   /* (also what hangs on a temporary object) */
    al->parent = from;
    al->mark = AL_MARK;
}

/* ---- Ownership in property accessors (SPEC 2.2): what belongs to the running accessor call - in one of its scopes `lists`, or handed to a setter by the
 * property assignment of another accessor (`mine`, the argument list it found in g_acc.handOff on entry) - goes to `this` when it is assigned to a field of
 * `this`, and to the setter like `take x` when it is assigned to a property. */
FIRE_FN Owned* accMine(Value v, OwnList* const* lists, int n, OwnList* mine) {
    Owned* o = ownedOf(v);
    int i;
    if (!o || !o->owner) return NULL;
    if (mine && o->owner == mine) return o;
    for (i = 0; i < n; i++) if (o->owner == lists[i]) return o;
    return NULL;
}
/* `this.field = v` (after the store): `this` takes v over; a getter (`track`) remembers it for its `return` (accReturn). */
FIRE_FN void accKeep(Value self, Value obj, Value v, OwnList* const* lists, int n, OwnList* mine, bool track) {
    Owned* o;
    if (obj.kind != K_Class || self.kind != K_Class || !sameLeaf(obj, self) || !leafAlive(self)) return;
    o = accMine(v, lists, n, mine);
    if (!o || o == &asObj(self)->h) return;
    takeToObject(o, asObj(self));
    if (!track || !objOwns(asObj(self), o)) return;
    if (g_acc.top == g_acc.cap) {
        g_acc.cap = g_acc.cap ? g_acc.cap * 2 : 16;
        g_acc.items = (AccEntry*)fire_realloc(g_acc.items, g_acc.cap * sizeof(AccEntry));
        if (!g_acc.items) allocFailed();
    }
    g_acc.items[g_acc.top].o = o;
    g_acc.items[g_acc.top].slot = o->slot;
    g_acc.items[g_acc.top].gen = o->gen;
    g_acc.top++;
}
/* `return r` of a getter (`base`: g_acc.top when it started): a value its `this` took over in this call belongs to the call again (`to`: its function scope),
 * so that it goes to the caller like a returned local. `done`: the function ends now (not a `finally` first) - it forgets what this call remembered. */
FIRE_FN void accReturn(Value r, Value self, uint32_t base, OwnList* to, bool done) {
    Owned* o = ownedOf(r);
    uint32_t i;
    if (o && self.kind == K_Class && leafAlive(self) && objOwns(asObj(self), o))
        for (i = base; i < g_acc.top; i++)
            if (g_acc.items[i].o == o && g_acc.items[i].slot == o->slot && g_acc.items[i].gen == o->gen) { ownUnlink(o); ownLink(to, o); break; }
    if (done && g_acc.top > base) g_acc.top = base;
}
/* `obj.Prop = v`: v travels in the argument list `al` of the setter call (like `take x`); the setter finds `al` in g_acc.handOff. Returns where v was (NULL:
 * not the accessor's, nothing handed over). */
FIRE_FN OwnList* accHandOver(Value v, OwnList* const* lists, int n, OwnList* mine, OwnList* from, OwnList* al) {
    Owned* o = accMine(v, lists, n, mine);
    OwnList* was;
    if (!o) return NULL;
    was = o->owner;
    takeArg(v, from, al);
    g_acc.handOff = al;
    return was;
}
/* ... after the call: when no setter took the hand-over (the name was a field of that object), v goes back to where it was (`giveBack`). The caller then
 * finishes `al` (finishArgs): what the setter did not keep dies. */
FIRE_FN void accHandEnd(Value v, OwnList* was, OwnList* al, bool giveBack) {
    if (giveBack && was && g_acc.handOff == al) {
        Owned* o = ownedOf(v);
        if (o && o->owner == al) { ownUnlink(o); ownLink(was, o); }
    }
    g_acc.handOff = NULL;
}
/* The start of a setter: the hand-over is its own (NULL: none). */
FIRE_FN OwnList* accTakeHandOff(void) { OwnList* l = g_acc.handOff; g_acc.handOff = NULL; return l; }

/* ---------------------------------------------------------------------------------------------------------------------
 * What travels along: `return` and `Takes.*` (SPEC 2.2, 2.3)
 * --------------------------------------------------------------------------------------------------------------------- */
enum { TK_THIS = 0, TK_CHILDREN = 1, TK_LOCALS = 2, TK_ALL = 3 };   /* the values of the enum `Takes` */
#define F_VISIT ((uint8_t)128)   /* (while walking the graph of references) */

/* The scopes of the running call (their lists): what belongs to one of them - also through objects that belong to them - is "local". */
typedef struct LocalScopes { OwnList* const* lists; int n; } LocalScopes;

/* The list of the scope that a thing finally belongs to (through the objects that own it); null for what travels. */
FIRE_FN OwnList* scopeListOf(const Owned* o) {
    OwnList* l = o->owner;
    while (l && l->holder) l = l->holder->owner;
    return l;
}
FIRE_FN bool isLocalNode(const Owned* o, const LocalScopes* s) {
    OwnList* l = scopeListOf(o);
    int i;
    if (!l) return false;
    for (i = 0; i < s->n; i++) if (s->lists[i] == l) return true;
    return false;
}
/* `ancestor` is `o` or stands in its chain of owners. */
FIRE_FN bool ownsTransitively(const Owned* ancestor, const Owned* o) {
    const Owned* a = o;
    while (a) {
        OwnList* l;
        if (a == ancestor) return true;
        l = a->owner;
        a = l ? l->holder : NULL;
    }
    return false;
}

/* A growing stack of headers (free it with ownedStackFree). */
typedef struct OwnedStack { Owned** items; size_t count, cap; } OwnedStack;
FIRE_FN void ownedStackPush(OwnedStack* s, Owned* o) {
    if (s->count == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 64;
        s->items = (Owned**)fire_realloc(s->items, s->cap * sizeof(Owned*));
        if (!s->items) allocFailed();
    }
    s->items[s->count++] = o;
}
FIRE_FN void ownedStackFree(OwnedStack* s) { free(s->items); s->items = NULL; s->count = s->cap = 0; }

/* The list that what `node` points to joins when it moves: the object that points to it - for an array the object that owns the array, else the array itself
 * (an array can own). */
/* (An object: its list as it is - NULL when it owns nothing yet; moveReachable makes it only when something really moves, see fire_carrierList.) */
FIRE_FN OwnList* carrierOf(Owned* node) {
    if (node->okind == O_Object) return ((Obj*)node)->ext ? &((Obj*)node)->ext->owned : NULL;
    if (node->okind == O_Lambda) return &lamOfOwned(node)->store;
    if (node->okind == O_Array) {
        Arr* a;
        if (node->owner && node->owner->holder) return node->owner;
        a = (Arr*)node;
        if (!a->parts) a->parts = newPartsList(&a->h);
        return a->parts;
    }
    return NULL;
}

/* Generated when the program uses a `Takes` mode and has classes that implement IEnumerable: hands the items of such an object (through its enumerator) to
 * `sink`. False for an object that is not enumerable (or when an exception ended the enumeration). */
typedef bool (*EnumerateItemsFn)(Value obj, OwnList* list, void (*sink)(Value, void*), void* ctx);
extern FIRE_RT_DATA EnumerateItemsFn g_enumerateItems;

/* Where what moves goes: a list, or an object whose list is made when the first value moves into it (most objects own nothing). */
typedef struct fire_Carrier { OwnList* list; Obj* obj; } fire_Carrier;
FIRE_FN OwnList* fire_carrierList(fire_Carrier* c) { if (!c->list && c->obj) c->list = objOwned(c->obj); return c->list; }
FIRE_FN bool fire_carrierHas(const fire_Carrier* c) { return c->list != NULL || c->obj != NULL; }
FIRE_FN Owned* fire_carrierHolder(const fire_Carrier* c) { return c->obj ? &c->obj->h : c->list ? c->list->holder : NULL; }
/* Moves `child` there (unless it would end up below itself). */
FIRE_FN void fire_carrierTake(fire_Carrier* c, Owned* child) {
    Owned* holder;
    bool cycle;
    if (!fire_carrierHas(c) || (c->list && child->owner == c->list)) return;
    holder = fire_carrierHolder(c);
    cycle = child->okind == O_Object && holder && ownsTransitively(child, holder);
    if (!cycle) { OwnList* l = fire_carrierList(c); if (child->owner) ownUnlink(child); ownLink(l, child); }
}
typedef struct fire_MoveSink { fire_Carrier* carrier; OwnedStack* seen; } fire_MoveSink;
FIRE_FN void fire_moveSinkItem(Value v, void* ctx) {
    fire_MoveSink* k = (fire_MoveSink*)ctx;
    Owned* child = ownedOf(v);
    if (!child || (child->flags & (1 | F_VISIT))) return;
    child->flags |= F_VISIT;
    ownedStackPush(k->seen, child);
    fire_carrierTake(k->carrier, child);
}

/* Takes what hangs on `root` along (the root has its new owner already), by `mode`: TK_CHILDREN what it points to directly, TK_LOCALS everything reachable that
 * belongs to a scope of the call (recursively), TK_ALL everything reachable. A thing that moves belongs to the object that points to it; what would end up
 * below itself stays where it is. Every node is visited once. TK_CHILDREN of an IEnumerable takes its items (through the enumerator, which lives in `here`,
 * null: none) instead of its fields. */
/* One value that hangs on a node of moveReachable: it moves to `carrier` (by the mode) and is walked further. (A lambda is a node: what it captured is in its
 * store.) */
#define FIRE_OWNABLE_KINDS ((1u << K_Class) | (1u << K_Array) | (1u << K_Buffer) | (1u << K_Lambda))   /* (the kinds ownedOf can give a header for) */
FIRE_FN void fire_moveChild(Value v, fire_Carrier* carrier, int mode, const LocalScopes* locals, OwnedStack* work, OwnedStack* seen) {
    Owned* child = ownedOf(v);
    bool move, descend;
    if (!child) return;
    if (child->flags & (1 | F_VISIT)) return;
    child->flags |= F_VISIT;
    ownedStackPush(seen, child);
    move = mode != TK_LOCALS || isLocalNode(child, locals);
    descend = mode == TK_ALL || (mode == TK_LOCALS && (move || (child->owner && child->owner->holder && (child->owner->holder->flags & F_VISIT))));
    if (move) fire_carrierTake(carrier, child);
    if (descend) ownedStackPush(work, child);
}

FIRE_FN void moveReachable(Owned* root, int mode, const LocalScopes* locals, OwnList* here) {
    OwnedStack work = {NULL, 0, 0}, seen = {NULL, 0, 0};
    size_t k;
    if (mode == TK_THIS) return;
    root->flags |= F_VISIT;
    ownedStackPush(&seen, root);
    ownedStackPush(&work, root);
    while (work.count) {
        Owned* node = work.items[--work.count];
        fire_Carrier carrier;
        Value* items;
        uint32_t n, i;
        carrier.list = carrierOf(node);
        carrier.obj = node->okind == O_Object ? (Obj*)node : NULL;
        if (mode == TK_CHILDREN && node->okind == O_Object && g_enumerateItems && here) {
            fire_MoveSink sink;
            sink.carrier = &carrier;
            sink.seen = &seen;
            if (g_enumerateItems(ObjV((Obj*)node), here, fire_moveSinkItem, &sink)) continue;
        }
        if (node->okind == O_Object) { Obj* ob = (Obj*)node; items = objFields(ob); n = ob->nfields; }
        else if (node->okind == O_Array) { Arr* a = (Arr*)node; items = arrValues(a); n = items ? a->length : 0; }   /* (a packed array holds numbers only) */
        else if (node->okind == O_Lambda) { Lam* l = lamOfOwned(node); items = lamCaps(l); n = l->ncaps; }
        else continue;
        /* (the test for a thing that can be owned - an object, an array, a buffer, a lambda - at the place: an array of numbers is walked without a call per element) */
        for (i = 0; i < n; i++) if ((FIRE_OWNABLE_KINDS >> items[i].kind) & 1u) fire_moveChild(items[i], &carrier, mode, locals, &work, &seen);
    }
    for (k = 0; k < seen.count; k++) seen.items[k]->flags &= (uint8_t)~F_VISIT;
    ownedStackFree(&work);
    ownedStackFree(&seen);
}

/* `return`: a value that belongs to one of the scopes that are left (directly or through objects that belong to them) does not die with them: it travels to
 * the caller, and everything that hangs on it and also belongs to those scopes goes along (SPEC 2.3). */
FIRE_FN void transferTree(Value v, OwnList* const* lists, int n) {
    Owned* o = ownedOf(v);
    LocalScopes scopes;
    if (!o) return;
    scopes.lists = lists;
    scopes.n = n;
    if (!isLocalNode(o, &scopes)) return;
    ownUnlink(o);   /* (the caller takes it over: adopt) */
    moveReachable(o, TK_LOCALS, &scopes, NULL);
}

/* After a call with arguments that travelled in `al` (SPEC 2.1: they belong to the call): what the call returned freshly takes along what still hangs on it
 * in `al` (`return new W(arg)`, a lambda that captured an argument - like the scopes of the call at its `return`), the rest dies. */
FIRE_FN void fire_carryFromArgs(Value v, OwnList* al) {
    Owned* o = ownedOf(v);
    LocalScopes scopes;
    if (o) {
        if (o->owner) return;   /* (only a value the call handed back: on its way to the caller's `adopt`) */
        scopes.lists = &al;
        scopes.n = 1;
        moveReachable(o, TK_LOCALS, &scopes, NULL);
    }
}
/* The arguments are scopes of the call (SPEC 2.3): what the call returned that belongs to `al` - directly or through objects in it (an element of a list
 * that was passed as `Boxes()`, a field of an argument object) - leaves `al` (the caller's `adopt` takes it), like a local of the callee at its `return`
 * (the VM keeps such arguments in the callee's base scope, vmReturn's transferTree sees them there). */
FIRE_FN void finishArgs(Value result, OwnList* al) {
    Owned* o = ownedOf(result);
    g_argIn = NULL;   /* (`try x.Take...`: a callee that was no fire function did not take it) */
    /* (a `resume(value)` that passes this call on its way to the throw: the value goes to the throw like a returned one - what the call took in `al` goes along, SPEC 7.6) */
    if (FIRE_UNLIKELY(g_unwind.active) && g_unwind.kind == UW_RESUME && al->head) transferTree(g_unwind.value, &al, 1);
    if (o && o->owner && (o->owner == al || (al->head && scopeListOf(o) == al))) ownUnlink(o);
    if (al->head) fire_carryFromArgs(result, al);
    if (al->head) destroyList(al);
}

/* ---- The first slot owns an unclaimed value (SPEC 2.1) ----
 * `new`, literals, copies and what a call hands back belong to the statement temporaries of the current scope (a list `from` with `home` set) until a slot
 * claims them; the end of the statement leaves the temporaries (`leave`: their mark keeps the pool, which belongs to the scope). */

/* A slot claims `o` if it is still in the temporaries `from`: it goes to `to`, and what hangs on it and is still in `from` goes along (to the object that
 * points to it - the inner copies of a `copy`, the parts of a literal). */
FIRE_FN void claimTree(Owned* o, OwnList* from, OwnList* to) {
    LocalScopes scopes;
    if (!o || scopeListOf(o) != from || !to) return;   /* (also what hangs on a temporary object: `Type.Of(c).Find("x")`) */
    ownUnlink(o);
    ownLink(to, o);
    if (from->head) { scopes.lists = &from; scopes.n = 1; moveReachable(o, TK_LOCALS, &scopes, NULL); }
}
/* `var v = E`, `v = E`, a global: the scope's list claims an unclaimed value. */
FIRE_FN void claimToList(Value v, OwnList* from, OwnList* to) {
    claimTree(ownedOf(v), from, to);
}
/* `obj.f = E`, `arr[i] = E`, a field initializer: the object (the array) claims an unclaimed value. */
FIRE_FN void claimToHolder(Value holder, Value v, OwnList* from) {
    Owned* o = ownedOf(v);
    Owned* h = ownedOf(holder);
    LocalScopes scopes;
    Arr* a;
    if (!o || scopeListOf(o) != from || !h || h == o || h->okind == O_Buffer || h->okind == O_Lambda) return;
    if (h->okind == O_Object) {
        takeToObject(o, (Obj*)h);
        if (from->head && scopeListOf(o) != from) { scopes.lists = &from; scopes.n = 1; moveReachable(o, TK_LOCALS, &scopes, NULL); }
        return;
    }
    a = (Arr*)h;
    if (!a->parts) a->parts = newPartsList(&a->h);
    claimTree(o, from, a->parts);
}
/* An array literal: its elements are slots of the array - unclaimed ones belong to it. */
FIRE_FN void claimElements(Value arr, OwnList* from) {
    Owned* h = ownedOf(arr);
    Value* items;
    uint32_t i;
    if (!h || h->okind != O_Array || !from->head) return;
    items = arrValues((Arr*)h);
    if (!items) return;
    for (i = 0; i < ((Arr*)h)->length; i++) claimToHolder(arr, items[i], from);
}
/* A claim site of a setter (`obj.f = value`, after the store): the value goes to `obj` if the setter call still owns it (it is in the setter's argument list). */
FIRE_FN void claimKeep(Value obj, Value v, OwnList* mine) {
    Owned* o = ownedOf(v);
    if (!mine || !o || o->owner != mine || obj.kind != K_Class || !leafAlive(obj) || o == &asObj(obj)->h) return;
    takeToObject(o, asObj(obj));
}
/* A claim site of a setter (`Store(value)`): the value goes to the call (its argument list `al`) if the setter call still owns it. */
FIRE_FN void claimArg(Value v, OwnList* mine, OwnList* here, OwnList* al) {
    Owned* o = ownedOf(v);
    if (mine && o && o->owner == mine) takeArg(v, here, al);
}

enum { OM_TakeLocal, OM_TakeUpwards, OM_TakeGlobal, OM_TakeTo };
#ifdef FIRE_THREADS
FIRE_FN void takeGlobalMain(Owned* o);
FIRE_FN bool takeGlobalSafe(Owned* o);
#endif

/* `5.TakeTo(b)`, `try s.TakeLocal()` (through `any`): a value type has no Take... - the VM's MissingMemberException of a method it does not know (`argc`:
 * the arguments of the call). True when it was thrown. */
FIRE_COLD FIRE_FN bool ownValueType(int method, Value self, int argc, bool isTry) {
    static const char* const names[] = { "Local", "Upwards", "Global", "To" };
    char name[24];
    if (self.kind == K_Class || self.kind == K_Array || self.kind == K_Buffer || self.kind == K_Lambda) return false;
    snprintf(name, sizeof name, "%s%s", isTry ? "tryTake" : "Take", names[method & 3]);
    missingMethod(self, name, argc);
    return true;
}

/* `x.TakeLocal()`, `x.TakeUpwards()`, `x.TakeGlobal()`, `x.TakeTo(obj)` on an object, an array or a buffer (SPEC 2.2). */
/* (`Take...` of a value that is no longer this strand's to move: a destroyed one - the DestroyedException -, a record lent to it - access denied) */
FIRE_COLD FIRE_FN void ownGoneError(Value self) {
    if ((self.kind == K_Class || self.kind == K_Array || self.kind == K_Buffer) && leafAlive(self))
        accessDenied("A lent record belongs to the thread that sent it: 'Take...' is for its owner - 'copy r' makes one of your own.");
    else ownDestroyedError(self.kind == K_Class ? "object" : self.kind == K_Array ? "array" : self.kind == K_Buffer ? "buffer" : "lambda");
}
FIRE_FN void ownMethod(int method, Value self, Value arg, OwnList* here) {
    Owned* o = ownedOf(self);
    if (!o && ownValueType(method, self, method == OM_TakeTo || (method == OM_TakeGlobal && arg.kind == K_Bool) ? 1 : 0, false)) return;
    if (!o) { ownGoneError(self); return; }
    if (o->flags & 1) { ownDestroyedError(ownKindName(o->okind)); return; }   /* (destroyed, its batch not over yet) */
    switch ((int)method) {
        case OM_TakeLocal:
            if (here->home) here = here->home;   /* (the scope itself, not its statement temporaries) */
            if (o->owner) ownUnlink(o);
            ownLink(here, o);
            break;
        case OM_TakeUpwards: {
            OwnList* current = o->owner;
            if (!current || current->holder) { ownError("TakeUpwards is only valid if the current owner is a scope."); return; }
            if (!current->parent) { ownError("TakeUpwards: the current scope has no parent scope (already global)."); return; }
            ownUnlink(o);
            ownLink(current->parent, o);
            break;
        }
        case OM_TakeGlobal:
            /* `x.TakeGlobal()`: the global scope of the main program - also in a fire thread (rule 10: it is the main program's then, its reference stays
             * valid); `x.TakeGlobal(true)` (`arg`: currentThread): the global scope of the running thread */
#ifdef FIRE_THREADS
            if (g_isThread && !(arg.kind == K_Bool && arg.i)) { if (takeGlobalSafe(o)) takeGlobalMain(o); break; }
#endif
            if (o->owner) ownUnlink(o);
            ownLink(g_globalOwn, o);
            break;
        default:
            if (FIRE_UNLIKELY(arg.kind != K_Class)) { kindError("TakeTo on a value of type %s which is not an object.", arg.kind); return; }   /* (the VM's ArgumentException) */
            takeToObject(o, asObj(arg));
            break;
    }
}

/* The same with a `Takes` mode: what hangs on the value goes along (SPEC 2.2); `lists` are the scopes of the running call. */
FIRE_FN void ownMethodT(int method, Value self, Value arg, Value mode, OwnList* here, OwnList* const* lists, int n) {
    Owned* o;
    if (!ownedOf(self) && ownValueType(method, self, (method == OM_TakeTo ? 2 : 1) + (method == OM_TakeGlobal && arg.kind == K_Bool ? 1 : 0), false)) return;
    if (method == OM_TakeGlobal && mode.kind == K_Bool) { arg = mode; mode = Int(TK_THIS); }   /* (`x.TakeGlobal(true)`: no mode, the flag) */
    if (mode.kind != K_Int || mode.i < TK_THIS || mode.i > TK_ALL) { ownError("The mode of Take... must be one of Takes.This, Takes.Children, Takes.Locals, Takes.All."); return; }
#ifdef FIRE_THREADS
    if (method == OM_TakeGlobal && g_isThread && !(arg.kind == K_Bool && arg.i) && mode.i != TK_THIS) {
        /* (to the main program with a mode: what goes along comes below the value first - here, in the thread - then the check and the move) */
        o = ownedOf(self);
        if (o && !(o->flags & 1)) {
            LocalScopes scopes;
            scopes.lists = lists;
            scopes.n = n;
            moveReachable(o, (int)mode.i, &scopes, here);
        }
        ownMethod(method, self, arg, here);
        return;
    }
#endif
    ownMethod(method, self, arg, here);
    if (mode.i == TK_THIS || g_unwind.active) return;   /* (it threw: nothing more moves) */
    o = ownedOf(self);
    if (o && !(o->flags & 1)) {
        LocalScopes scopes;
        scopes.lists = lists;
        scopes.n = n;
        moveReachable(o, (int)mode.i, &scopes, here);
    }
}

/* `try x.Take...(...)` (SPEC 2.2): only the owner moves the thing - it has to belong to a scope of the running call (`lists`) or to the current object
 * (`thisValue`). True when it moved. */
/* Does the running call own `o` (`try x.Take...`, `try take x`)? It belongs to a scope of the call (`lists`: its scopes), to the argument list the call was
 * given (`myArgs`) or to the current object (`thisValue`). */
FIRE_FN bool ownedByCall(Owned* o, OwnList* const* lists, int n, Value thisValue, OwnList* myArgs) {
    int i;
    if (!o || (o->flags & 1)) return false;
    for (i = 0; i < n; i++) if (o->owner == lists[i] || (lists[i] && o->owner && o->owner->home == lists[i])) return true;
    /* the result of a call that was passed on (`f(g())`, `f(take x)`) belongs to the called function: natively it travels in the argument list of the call -
     * the one the running function was given (`myArgs`: the caller set g_argIn right before the call, the function took it on entry) */
    if (myArgs && o->owner == myArgs) return true;
    /* a statement temporary of a caller (a fresh receiver `[3, 1, 2].OrderBy(k)`, the result of a call passed straight on): nobody holds it, it would die at
     * the end of that statement - `try` takes it too (DECISIONS, Nachtrag 22.12.2026 (4), point 3) */
    if (o->owner && o->owner->home != NULL) return true;
    return thisValue.kind == K_Class && leafAlive(thisValue) && objOwns(objAt(thisValue), o);
}

/* `try take x` (SPEC 2.2): true when the running call owns x (then the take that follows moves it; otherwise nothing changes). */
FIRE_FN bool tryTakeOwned(Value v, OwnList* const* lists, int n, Value thisValue, OwnList* myArgs) { return ownedByCall(ownedOf(v), lists, n, thisValue, myArgs); }

/* `x??.name` (a conditional access that checks the member at run time) for a value that is no object: the members it has without a class of the program -
 * the ownership methods of what is owned, `Length` of texts, arrays and buffers, the built-in methods of the value types (the VM: BuiltinMembers). A destroyed
 * value has none. */
FIRE_FN bool fire_builtinHas(Value v, const char* name) {
    bool own = !strcmp(name, "TakeTo") || !strcmp(name, "TakeLocal") || !strcmp(name, "TakeUpwards") || !strcmp(name, "TakeGlobal");
    bool length = !strcmp(name, "Length") || !strcmp(name, "length") || !strcmp(name, "Count");   /* (`Count` the same: IReadOnlyList, DECISIONS Nachtrag 21.12.2026) */
    /* (every value but undefined has ToString(): the text `"" + v` gives - DECISIONS D14; a buffer decodes its bytes) */
    if (!strcmp(name, "ToString") && v.kind != K_Undefined && v.kind != K_Class) return true;
    switch (v.kind) {
        case K_String: return length || !strcmp(name, "ToBytes") || !strcmp(name, "ToUnicode");
        case K_Char: return !strcmp(name, "ToByte") || !strcmp(name, "ToUnicode");
        case K_Int: return !strcmp(name, "ToChar") || (v.reserved != 0 && (!strcmp(name, "ToString") || !strcmp(name, "HasFlag")));   /* (reserved: an enum) */
        case K_Array: return ownedOf(v) && (own || length || !strcmp(name, "GetEnumerator"));
        case K_Buffer: return ownedOf(v) && (own || length || !strcmp(name, "littleEndian") || !strcmp(name, "GetEnumerator") || !strcmp(name, "ToString")
            || !strcmp(name, "ToUnicode") || !strcmp(name, "ToUnicodeChar") || !strcmp(name, "ToLittleEndian") || !strcmp(name, "ToBigEndian")
            || fire_bufMethodName(name));
        case K_Lambda: return ownedOf(v) && own;
        default: return false;
    }
}
#ifdef FIRE_MODULES
/* ... for any value, with the tables of the members of the classes (a build with modules: the classes of other modules are not known to the generated code) */
FIRE_FN bool fire_hasMemberDyn(Value v, const char* name) {
    const FireMembers* const* tables;
    char accessor[160];
    size_t n = strlen(name);
    if (v.kind != K_Class) return fire_builtinHas(v, name);
    if (!leafAlive(v)) return false;
    if (!strcmp(name, "TakeTo") || !strcmp(name, "TakeLocal") || !strcmp(name, "TakeUpwards") || !strcmp(name, "TakeGlobal")) return true;
    tables = g_classDescs[asObj(v)->cls].members;
    for (; tables && *tables; tables++) {
        uint32_t i;
        for (i = 0; i < (*tables)->nfields; i++) if (!strcmp((*tables)->fields[i].name, name)) return true;
        for (i = 0; i < (*tables)->nmethods; i++) {
            const char* m = (*tables)->methods[i].name;
            if (!strcmp(m, name)) return true;
            if (n + 5 < sizeof accessor && (!strncmp(m, "get_", 4) || !strncmp(m, "set_", 4)) && !strcmp(m + 4, name)) return true;
        }
    }
    return false;
}
#endif

/* `x is from local`: x belongs to a scope of the running call (`lists`, its statement temporaries included) or to the argument list it was given (`myArgs`);
 * `x is from global`: to the global scope. A value type belongs to nothing (false). */
FIRE_FN bool isFromLocal(Value v, OwnList* const* lists, int n, OwnList* myArgs) {
    Owned* o = ownedOf(v);
    int i;
    if (!o || !o->owner) return false;
    for (i = 0; i < n; i++) if (o->owner == lists[i] || (lists[i] && o->owner->home == lists[i])) return true;
    return myArgs && o->owner == myArgs;
}
/* `x is temporary` (SPEC 6): x belongs to the statement temporaries of a scope - the running one's or a caller's (a fresh receiver, the result of a call
 * passed straight on). A fresh argument is none: it belongs to the call. False for what has no owner, for a destroyed value and for undefined. */
FIRE_FN bool isTemporary(Value v) {
    Owned* o = ownedOf(v);
    return o && !(o->flags & 1) && o->owner && o->owner->home != NULL;
}
FIRE_FN bool isFromGlobal(Value v) {
    Owned* o = ownedOf(v);
    return o && o->owner && (o->owner == g_globalOwn || o->owner->home == g_globalOwn);
}
/* (`mode` undefined: the call has no `Takes` mode - the generator passes none) */
FIRE_FN bool ownMethodTry(int method, Value self, Value arg, Value mode, OwnList* here, OwnList* const* lists, int n, Value thisValue, OwnList* myArgs) {
    Owned* o = ownedOf(self);
    bool hasMode = mode.kind != K_Undefined;
    if (!hasMode) mode = Int(TK_THIS);
    /* (a value type: the VM's MissingMemberException, with the count of the arguments of the call - the mode and the flag of TakeGlobal included) */
    if (!o && ownValueType(method, self, (method == OM_TakeTo ? 1 : 0) + (arg.kind == K_Bool ? 1 : 0) + (hasMode ? 1 : 0), true)) return false;
    /* (a mode that is no `Takes` value: the ArgumentException before the test of the owner, as in the VM - a TakeGlobal flag is no mode) */
    if (hasMode && !(method == OM_TakeGlobal && mode.kind == K_Bool) && (mode.kind != K_Int || mode.i < TK_THIS || mode.i > TK_ALL)) {
        ownError("The mode of Take... must be one of Takes.This, Takes.Children, Takes.Locals, Takes.All.");
        return false;
    }
    if (!o) return false;   /* (destroyed: it belongs to nothing - `try` is false, as in the VM) */
    if (!ownedByCall(o, lists, n, thisValue, myArgs)) return false;
    ownMethodT(method, self, arg, mode, here, lists, n);
    return !g_unwind.active;
}

/* ---------------------------------------------------------------------------------------------------------------------
 * `flat x` and `copy x` (SPEC 2.4): no constructor runs, the copy belongs to `owner` like any new value.
 * --------------------------------------------------------------------------------------------------------------------- */
/* `[NoCopy]` on the class or a base class (FireClassDesc.flags 1): flat/copy never duplicate an instance of it. */
FIRE_FN bool classNoCopy(uint32_t cls) { return cls < g_classDescCount && (g_classDescs[cls].flags & 1u) != 0; }
/* ... an ArgumentException instead (the text of RuntimeClass.NoCopyMessage in the VM). `op`: NULL for flat/copy, else the copy of a thread
 * ("taking", "fire global", "sync" - sync always reaches it through a field or an element). */
FIRE_COLD FIRE_FN Value noCopyErrorOp(uint32_t cls, bool nested, const char* op) {
    char text[400];
    const char* name = cls < g_classDescCount && g_classDescs[cls].name ? g_classDescs[cls].name : "?";
    if (!op) {
        if (nested) snprintf(text, sizeof text, "'%s' cannot be copied ([NoCopy]) - 'copy' reaches an instance of it (a field or an element of the copied value); it exists only once, share the reference instead.", name);
        else snprintf(text, sizeof text, "'%s' cannot be copied ([NoCopy]) - an instance of it exists only once; share the reference or pass it on with 'take'.", name);
    } else if (nested || strcmp(op, "sync") == 0)
        snprintf(text, sizeof text, "'%s' cannot be copied ([NoCopy]) - '%s' reaches an instance of it (a field or an element of the copied value), which exists only once.", name, op);
    else snprintf(text, sizeof text, "'%s' cannot be copied ([NoCopy]) - '%s' would copy an instance of it, which exists only once.", name, op);
    return fireError("ArgumentException", text);
}
FIRE_COLD FIRE_FN Value noCopyError(uint32_t cls, bool nested) { return noCopyErrorOp(cls, nested, NULL); }
/* The operand of flat/copy is a destroyed object (its memory is freed: nothing of it can be read): the DestroyedException, like every other use of it
 * (docs/language/13-ownership.md; VM and native the same). */
FIRE_COLD FIRE_FN Value copyDestroyedError(Value v) {
    const char* text = "An already destroyed object cannot be copied.";
#ifdef FIRE_THREADS
    if (handedOverRef(v)) text = "An object that was handed over to a thread ('fire handover') cannot be copied.";
#else
    (void)v;
#endif
#ifdef FIRE_EXCEPTIONS
    return throwValue(makeDestroyedError(fire_asciiMessage(text)));
#else
    fatalException("DestroyedException", text);
    FIRE_NOT_REACHED(Undef())
#endif
}

FIRE_FN Value flatCopy(Value v, OwnList* owner) {
    uint32_t i;
    switch (v.kind) {
        case K_Class: {
            Obj* src;
            Value c;
            Obj* dst;
            if (FIRE_UNLIKELY(!leafAlive(v))) return copyDestroyedError(v);
            src = asObj(v);
            if (FIRE_UNLIKELY(classNoCopy(src->cls))) return noCopyError(src->cls, false);
            c = newObjectR(src->cls, src->nfields, src->nraw, owner);
            dst = asObj(c);
            objSetTArgs(dst, objTArgs(src));
            fire_traceShare(dst, src);
            for (i = 0; i < src->nfields; i++) { objFields(dst)[i] = objFields(src)[i]; retain(objFields(dst)[i]); }
            if (src->nraw) memcpy(objRaw(dst), objRaw(src), src->nraw);   /* (the packed fields: numbers) */
            return c;
        }
        case K_Array: {
            Arr* src;
            Arr* dst;
            if (!ownedOf(v)) return destroyedError(v);
            src = arrOf(v);
            if ((dst = packedCopy(src, owner)) != NULL) return ArrV(dst);
            dst = allocArr(src->length, owner);
            if (!arrCopyTyped(dst, src))   /* (a copy of a typed array is typed; a packed one copies its numbers) */
                for (i = 0; i < src->length; i++) { arrItems(dst)[i] = arrItems(src)[i]; retain(arrItems(dst)[i]); }
            return ArrV(dst);
        }
        case K_Buffer: {
            Buf* src;
            Buf* dst;
            if (!ownedOf(v)) return destroyedError(v);
            src = bufOf(v);
            dst = bufCopy(src, owner);
            return BufV(dst);
        }
        case K_Lambda: return ownedOf(v) ? lamCopy(v, false, owner) : v;
        default: return v;
    }
}

/* The identity table of a deep copy: original -> copy (open addressing on the address). */
typedef struct CopyMap {
    const void** from;
    Value* to;
    uint32_t cap, count;
} CopyMap;
FIRE_FN uint32_t copyMapHash(const void* p) { return (uint32_t)(((uintptr_t)p >> 4) * 2654435761u); }
FIRE_FN void copyMapFree(CopyMap* m) { free((void*)m->from); free(m->to); m->from = NULL; m->to = NULL; m->cap = m->count = 0; }
FIRE_FN void copyMapGrow(CopyMap* m) {
    uint32_t newCap = m->cap ? m->cap * 2 : 32, i;
    const void** nf = (const void**)fire_calloc(newCap, sizeof(void*));
    Value* nt = (Value*)fire_malloc(newCap * sizeof(Value));
    if (!nf || !nt) allocFailed();
    for (i = 0; i < m->cap; i++)
        if (m->from[i]) {
            uint32_t k = copyMapHash(m->from[i]) & (newCap - 1);
            while (nf[k]) k = (k + 1) & (newCap - 1);
            nf[k] = m->from[i];
            nt[k] = m->to[i];
        }
    free((void*)m->from);
    free(m->to);
    m->from = nf; m->to = nt; m->cap = newCap;
}
FIRE_FN Value* copyMapFind(CopyMap* m, const void* key) {
    uint32_t k;
    if (!m->cap) return NULL;
    k = copyMapHash(key) & (m->cap - 1);
    while (m->from[k]) { if (m->from[k] == key) return &m->to[k]; k = (k + 1) & (m->cap - 1); }
    return NULL;
}
FIRE_FN void copyMapPut(CopyMap* m, const void* key, Value value) {
    uint32_t k;
    if ((m->count + 1) * 2 > m->cap) copyMapGrow(m);
    k = copyMapHash(key) & (m->cap - 1);
    while (m->from[k]) k = (k + 1) & (m->cap - 1);
    m->from[k] = key; m->to[k] = value; m->count++;
}

/* `taking` (a copy for a fire thread) refuses a value that cannot be isolated: the program ends with the reason. */
FIRE_NORETURN FIRE_COLD FIRE_FN void takingViolation(const char* what) {
    fflush(stdout);
    fprintf(stderr, "fire runtime error: 'taking' rejected: %s\n", what);
    exitNow(1);
}

/* ... the same reason found before anything is copied (the check of `fire ... taking x`): the ArgumentException, the thread does not start. */
FIRE_COLD FIRE_FN Value takingRefused(const char* what) {
    char text[200];
    snprintf(text, sizeof text, "'taking' rejected: %s", what);
    return fireError("ArgumentException", text);
}

/* A growing array of anything (`elem` bytes per item). */
FIRE_FN void* fire_growPush(void* items, uint32_t* count, uint32_t* cap, size_t elem) {
    if (*count == *cap) {
        uint32_t next = *cap ? *cap * 2 : 16;
        if (FIRE_UNLIKELY((uint64_t)next * elem > (uint64_t)SIZE_MAX)) allocFailed();   /* (a 16-bit size_t: a list larger than 64 KB) */
        *cap = next;
        items = fire_realloc(items, (size_t)next * elem);
        if (!items) allocFailed();
    }
    return items;
}

typedef struct DeepCopier {
    OwnList* owner;
    bool taking;          /* a copy for a fire thread (`taking`): everything reachable is copied (whoever owns it), copies are marked; no lambdas/pointers */
    bool cross;           /* a copy that goes to another thread (`taking`, `sync`, a job): its strings are copies too (strCross) */
    bool noCopy;          /* `copy x` (and the arguments of a job): an instance of a `[NoCopy]` class is an ArgumentException */
    const char* noCopyOp; /* ... its text: NULL for copy, else "taking"/"fire global"/"sync" (noCopyErrorOp) */
    CopyMap objects;      /* object -> copy (the objects found, which are copied) */
    CopyMap containers;   /* array/buffer -> copy */
    Obj** order;
    uint32_t orderCount, orderCap;
    const void** seen;    /* arrays visited by the discovery */
    uint32_t seenCount, seenCap;
    Value* pending;
    uint32_t pendingCount, pendingCap;
} DeepCopier;

FIRE_FN void copierInit(DeepCopier* c, OwnList* owner) {
    memset(c, 0, sizeof *c);
    c->owner = owner;
}
FIRE_FN void copierFree(DeepCopier* c) {
    copyMapFree(&c->objects);
    copyMapFree(&c->containers);
    free(c->order);
    free((void*)c->seen);
    free(c->pending);
}
FIRE_FN void copierPushPending(DeepCopier* c, Value v) {
    if (v.kind != K_Class && v.kind != K_Array && !(c->taking && isPtr(v))) return;   /* nothing to discover */
    c->pending = (Value*)fire_growPush(c->pending, &c->pendingCount, &c->pendingCap, sizeof(Value));
    c->pending[c->pendingCount++] = v;
}
FIRE_FN bool copierSeenArray(DeepCopier* c, const void* a) {
    uint32_t i;
    for (i = 0; i < c->seenCount; i++) if (c->seen[i] == a) return true;
    return false;
}
/* Phase 1: everything reachable through fields and array elements (objects in discovery order); false: an instance of a `[NoCopy]` class is among them
 * (the ArgumentException is thrown, nothing is copied yet). A destroyed object stays a shared reference (its memory is freed). */
FIRE_FN bool copierDiscover(DeepCopier* c, Value start) {
    uint32_t i;
    copierPushPending(c, start);
    while (c->pendingCount) {
        Value v = c->pending[--c->pendingCount];
        if (c->taking && isPtr(v)) {
            const char* what = "raw pointers cannot be copied for a thread.";
            if (c->noCopy) { takingRefused(what); return false; }   /* the check before `taking` (noCopyFree): the ArgumentException */
            takingViolation(what);
        }
        if (v.kind == K_Class) {
            Obj* o;
            if (!leafAlive(v)) continue;
            o = asObj(v);
            if (copyMapFind(&c->objects, o)) continue;
            if ((o->h.flags & 8) && !(start.kind == K_Class && o == asObj(start))) continue;   /* (an actor reached through a field: its reference goes along, like `fire with`) */
            if (FIRE_UNLIKELY(c->noCopy && classNoCopy(o->cls))) { noCopyErrorOp(o->cls, start.kind != K_Class || o != asObj(start), c->noCopyOp); return false; }
            copyMapPut(&c->objects, o, Undef());   /* marks it as found; the copy is made in phase 2 */
            c->order = (Obj**)fire_growPush(c->order, &c->orderCount, &c->orderCap, sizeof(Obj*));
            c->order[c->orderCount++] = o;
            for (i = 0; i < o->nfields; i++) copierPushPending(c, objFields(o)[i]);
        } else if (v.kind == K_Array && ownedOf(v)) {
            Arr* a = arrOf(v);
            if (copierSeenArray(c, a)) continue;
            c->seen = (const void**)fire_growPush((void*)c->seen, &c->seenCount, &c->seenCap, sizeof(const void*));
            c->seen[c->seenCount++] = a;
            if (arrValues(a)) for (i = 0; i < a->length; i++) copierPushPending(c, arrValues(a)[i]);   /* (a packed array holds numbers only) */
        }
    }
    return true;
}
/* Phase 2: the copy of an object belongs to the copy of its owner when that is copied too, else to `owner`. */
FIRE_FN Value copierMaterialize(DeepCopier* c, Obj* o) {
    Value* done = copyMapFind(&c->objects, o);
    OwnList* target = c->owner;
    Value copy;
    if (done && done->kind == K_Class) return *done;
    if (o->h.owner && o->h.owner->holder && copyMapFind(&c->objects, o->h.owner->holder)) {
        Value holderCopy = copierMaterialize(c, (Obj*)o->h.owner->holder);
        target = objOwned(asObj(holderCopy));
    }
    copy = newObjectR(o->cls, o->nfields, o->nraw, target);
    objSetTArgs(asObj(copy), objTArgs(o));
    fire_traceShare(asObj(copy), o);
    if (c->taking) asObj(copy)->h.flags |= 16;   /* a copy for a thread: its destructor does not run when the thread ends */
    *copyMapFind(&c->objects, o) = copy;   /* replaces the "found" marker */
    return copy;
}
/* The list the copy of an array or buffer belongs to: the copy of its owner when that is copied too (an array in a field: the copied object; an inner array:
 * the copied outer array), else the owner of the whole copy - a field's array that went to the scope of the copy died with that scope while the copied object
 * lived on (`new Holder(copy bag)`). */
FIRE_FN OwnList* copierLeafOwner(DeepCopier* c, const Owned* h) {
    Owned* holder = h->owner ? h->owner->holder : NULL;
    Value* m;
    if (!holder) return c->owner;
    m = copyMapFind(&c->objects, holder);
    if (m && m->kind == K_Class) return objOwned(asObj(*m));
    m = copyMapFind(&c->containers, holder);
    if (m && m->kind == K_Array) { Arr* a = arrOf(*m); if (!a->parts) a->parts = newPartsList(&a->h); return a->parts; }
    return c->owner;
}
/* What a value becomes in the copy. */
#ifdef FIRE_THREADS
FIRE_FN Value lamTakeCopy(Value v, OwnList* travel, uint32_t rc);
#endif
FIRE_FN Value copierMap(DeepCopier* c, Value v) {
    uint32_t i;
    switch (v.kind) {
        case K_Class: { Value* m = leafAlive(v) ? copyMapFind(&c->objects, asObj(v)) : NULL; return m && m->kind == K_Class ? *m : v; }
        case K_Array: {
            Arr* src;
            Arr* dst;
            Value* m;
            Value r;
            if (!ownedOf(v)) return v;
            src = arrOf(v);
            m = copyMapFind(&c->containers, src);
            if (m) return *m;
            if ((dst = packedCopy(src, copierLeafOwner(c, &src->h))) != NULL) { r = ArrV(dst); copyMapPut(&c->containers, src, r); return r; }   /* (numbers only: nothing inside to copy) */
            dst = allocArr(src->length, copierLeafOwner(c, &src->h));
            r = ArrV(dst);
            copyMapPut(&c->containers, src, r);   /* before filling: an array may contain itself */
            if (!arrCopyTyped(dst, src))   /* (a copy of a typed array is typed; a packed one copies its numbers) */
                for (i = 0; i < src->length; i++) { arrItems(dst)[i] = copierMap(c, arrItems(src)[i]); retain(arrItems(dst)[i]); }
            return r;
        }
        case K_Buffer: {
            Buf* src;
            Buf* dst;
            Value* m;
            Value r;
            if (!ownedOf(v)) return v;
            src = bufOf(v);
            m = copyMapFind(&c->containers, src);
            if (m) return *m;
            dst = bufCopy(src, copierLeafOwner(c, &src->h));
            r = BufV(dst);
            copyMapPut(&c->containers, src, r);
            return r;
        }
        case K_Lambda: {   /* (a lambda with a store of its own: its captures copied - for a thread, like the rest it gets) */
            Value* m;
            Value r;
            if (!ownedOf(v)) return v;
            m = copyMapFind(&c->containers, v.p);
            if (m) return *m;
#ifdef FIRE_THREADS
            r = c->taking ? lamTakeCopy(v, c->owner, 0) : lamCopy(v, true, c->owner);
#else
            r = lamCopy(v, true, c->owner);
#endif
            copyMapPut(&c->containers, v.p, r);
            return r;
        }
        default: return c->cross ? strCross(v) : v;
    }
}
FIRE_FN Value copierRun(DeepCopier* c, Value root) {
    uint32_t i, f;
    if (!copierDiscover(c, root)) return Undef();
    for (i = 0; i < c->orderCount; i++) copierMaterialize(c, c->order[i]);
    for (i = 0; i < c->orderCount; i++) {
        Obj* src = c->order[i];
        Obj* dst = asObj(*copyMapFind(&c->objects, src));
        for (f = 0; f < src->nfields; f++) { objFields(dst)[f] = copierMap(c, objFields(src)[f]); retain(objFields(dst)[f]); }
        if (src->nraw) memcpy(objRaw(dst), objRaw(src), src->nraw);   /* (the packed fields: numbers) */
    }
    return copierMap(c, root);
}

/* `copy x`: the copy of everything reachable from x, once each (cycles included); what belonged to a copied object belongs to its copy. */
FIRE_FN Value deepCopy(Value v, OwnList* owner) {
    if (v.kind == K_Class && FIRE_UNLIKELY(!leafAlive(v))) return copyDestroyedError(v);
    if (v.kind == K_Class || ((v.kind == K_Array || v.kind == K_Buffer) && ownedOf(v))) {
        DeepCopier c;
        Value r;
        copierInit(&c, owner);
        c.noCopy = true;
        r = copierRun(&c, v);
        copierFree(&c);
        return r;
    }
    if (v.kind == K_Array || v.kind == K_Buffer) return destroyedError(v);
    if (v.kind == K_Lambda && ownedOf(v)) return lamCopy(v, true, owner);
    return v;
}

FIRE_FN Value copyValue(Value v, bool deep, OwnList* owner) { return deep ? deepCopy(v, owner) : flatCopy(v, owner); }
/* A deep copy that goes to another thread (the arguments of `fire global`): its strings are copies too. */
FIRE_FN Value deepCopyCross(Value v, OwnList* owner) {
    if (v.kind == K_Class && leafAlive(v)) {
        DeepCopier c;
        Value r;
        copierInit(&c, owner);
        c.noCopy = true;
        c.cross = true;
        r = copierRun(&c, v);
        copierFree(&c);
        return r;
    }
    return deepCopy(v, owner);
}

/* `[NoCopy]` before a copy for another thread (`taking`, the arguments of `fire global`, case A of `sync`): false - the ArgumentException is thrown - when
 * an instance of a `[NoCopy]` class is reachable from v through fields and array elements. Only looks (the discovery of a deep copy), so it runs before
 * anything is copied, queued or started; the VM walks the same way (ObjectCopier.RequireNoCopyFree). */
FIRE_FN bool noCopyFree(Value v, const char* op) {
    DeepCopier c;
    bool ok;
    if (v.kind != K_Class && !(v.kind == K_Array && ownedOf(v))) return true;
    copierInit(&c, NULL);
    c.noCopy = true;
    c.noCopyOp = op;
    c.taking = strcmp(op, "taking") == 0;   /* (a lambda or a pointer in it cannot be copied for a thread either) */
    ok = copierDiscover(&c, v);
    copierFree(&c);
    return ok;
}

/* `obj.field = copy x`: the copy belongs to the object (when it is being destroyed already, the copy goes with it at once). */
FIRE_FN Value copyOwned(Value target, Value v, bool deep) {
    Obj* t = asObj(target);
    if (t->h.flags & 1) {
        OwnList scratch;
        Value r;
        ownListInit(&scratch, 0, NULL);
        r = copyValue(v, deep, &scratch);
        destroyList(&scratch);
        return r;
    }
    return copyValue(v, deep, objOwned(t));
}

/* A copy-prefixed argument (`f(copy x)`): the copy travels in the argument list of the call and dies with it unless the callee keeps it. */
FIRE_FN Value copyArg(Value v, bool deep, OwnList* from, OwnList* al) {
    al->parent = from;
    al->mark = AL_MARK;
    return copyValue(v, deep, al);
}

/* `delete x`: destroys the object (destructor, everything it owns), array or buffer at once. */
FIRE_FN void deleteValue(Value v) {
    if (v.kind == K_Class) {
        Obj* o;
        if (!leafAlive(v)) return;   /* already dead: nothing to do (like in the VM) */
        o = objAt(v);
        if (o->h.owner) ownUnlink(&o->h);
        destroy(o);
    } else if (v.kind == K_Array || v.kind == K_Buffer || v.kind == K_Lambda) {
        Owned* o = ownedOf(v);
        if (o) destroyLeaf(o);
    } else kindError("'delete' expects an object, an array, a buffer or a lambda, not %s.", v.kind);
}

/* ---------------------------------------------------------------------------------------------------------------------
 * Output
 * --------------------------------------------------------------------------------------------------------------------- */
/* Writes UTF-16 text as UTF-8 (an unpaired surrogate becomes U+FFFD, like the .NET console encoding). */
FIRE_FN void writeUtf16(const fire_char16* s, uint32_t n, FILE* f) {
    char buf[256];
    size_t k = 0;
    uint32_t i;
    for (i = 0; i < n; i++) {
        uint32_t c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            i++;
        } else if (c >= 0xD800 && c <= 0xDFFF) c = 0xFFFD;
        if (k + 4 > sizeof buf) { fire_conWrite(buf, 1, k, f); k = 0; }
        if (c < 0x80) buf[k++] = (char)c;
        else if (c < 0x800) { buf[k++] = (char)(0xC0 | (c >> 6)); buf[k++] = (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { buf[k++] = (char)(0xE0 | (c >> 12)); buf[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (c & 0x3F)); }
        else { buf[k++] = (char)(0xF0 | (c >> 18)); buf[k++] = (char)(0x80 | ((c >> 12) & 0x3F)); buf[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (c & 0x3F)); }
    }
    if (k) fire_conWrite(buf, 1, k, f);
}

/* ---------------------------------------------------------------------------------------------------------------------
 * `extern` (SPEC 8.1): calls into C libraries. Values are converted at the call: strings to UTF-8, a pointer to a variable to a copy that is written back after
 * the call (like the VM does), results to values. The generated code brackets the call: externStringInit .. call .. externStringFree.
 * --------------------------------------------------------------------------------------------------------------------- */
FIRE_FN int64_t externInt(Value v) {
    switch (v.kind) {
        case K_Int: case K_Bool: case K_Char: return v.i;
        case K_Word: return (int64_t)v.w;   /* (a machine word: its bits) */
        case K_Float: return (int64_t)v.f;
        default: fatal("An extern function was called with an argument that is not a number.");
    }
    FIRE_NOT_REACHED(0)
}
FIRE_FN double externFloat(Value v) {
    if (v.kind == K_Float) return (double)v.f;
    if (v.kind == K_Int) return (double)v.i;
    if (v.kind == K_Word) return (double)v.w;
    fatal("An extern function was called with an argument that is not a number.");
    FIRE_NOT_REACHED(0)
}
/* A string that a C function returned (UTF-8), as a value of `list` (`undefined` for a null pointer). */
FIRE_FN Value externResultString(const char* utf8, OwnList* list) {
    size_t n;
    fire_char16* wide;
    uint32_t len;
    Value r;
    if (!utf8) return Undef();
    n = strlen(utf8);
    wide = (fire_char16*)fire_malloc((n + 1) * sizeof(fire_char16) * 2);
    if (!wide) allocFailed();
    len = utf8ToUtf16(utf8, wide, (uint32_t)((n + 1) * 2));
    r = newStrFrom(wide, len, list);
    free(wide);
    return r;
}
/* A string argument as UTF-8 (null for `undefined`). */
typedef struct ExternString { char* p; } ExternString;
FIRE_FN void externStringInit(ExternString* e, Value v) {
    const Str* s;
    size_t n = 0;
    uint32_t i;
    char* p;
    e->p = NULL;
    if (v.kind == K_Undefined) return;
    if (v.kind != K_String) fatal("An extern function was called with an argument that is not a string.");
    s = strOf(v);
    p = (char*)fire_malloc(blockSize(1, s->length, 4));
    if (!p) allocFailed();
    for (i = 0; i < s->length; i++) {
        uint32_t c = s->data[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < s->length) { c = 0x10000 + ((c - 0xD800) << 10) + (s->data[i + 1] - 0xDC00); i++; }
        if (c < 0x80) p[n++] = (char)c;
        else if (c < 0x800) { p[n++] = (char)(0xC0 | (c >> 6)); p[n++] = (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { p[n++] = (char)(0xE0 | (c >> 12)); p[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); p[n++] = (char)(0x80 | (c & 0x3F)); }
        else { p[n++] = (char)(0xF0 | (c >> 18)); p[n++] = (char)(0x80 | ((c >> 12) & 0x3F)); p[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); p[n++] = (char)(0x80 | (c & 0x3F)); }
    }
    p[n] = 0;
    e->p = p;
}
FIRE_FN void externStringFree(ExternString* e) { free(e->p); e->p = NULL; }
/* `byte name[]` of an `inline c` function: the bytes of the buffer and their number (null and 0 for `undefined`). A destroyed buffer is the exception (and
 * null/0 for the call the generated code still makes before it looks at the exception). */
FIRE_FN uint8_t* externBytes(Value v, uint32_t* length) {
    *length = 0;
    if (v.kind == K_Undefined) return NULL;
    if (FIRE_UNLIKELY(v.kind != K_Buffer)) fatal("An inline C function expects a byte buffer (byte[]).");
    if (FIRE_UNLIKELY(!leafAlive(v))) { destroyedError(v); return NULL; }
    *length = bufOf(v)->length;
    return bufOf(v)->data;
}

/* A pointer argument: a pointer to a variable gets 8 bytes of native memory with its value (and the new value is written back after the call). */
typedef struct ExternPtr {
    union { unsigned char bytes[8]; int64_t align; } buf;
    Value* target;
    uint8_t kind;
    void* raw;
    Value field;   /* a K_PtrField (a field declared `defined`): the new value goes back through it (checked like an assignment) */
} ExternPtr;
FIRE_FN void externPtrInit(ExternPtr* e, Value v) {
    Value cur;
    memset(e, 0, sizeof *e);
    if (v.kind == K_Undefined) return;
    if (v.kind == K_Int) { e->raw = (void*)(intptr_t)v.i; return; }   /* an address that was handed over as a number */
    if (!isPtr(v)) fatal("A pointer argument of an extern function expects a pointer.");
    if (v.kind == K_PtrByte) { e->raw = ptrAddr(v); return; }   /* a pointer into a byte buffer: its bytes */
    if (v.kind == K_PtrVar && FIRE_UNIT_OFFSET(v) != 0) fatal("A pointer argument of an extern function points outside of its variable.");
    if (v.kind == K_PtrField) { e->field = v; cur = ptrRead(v); }
    else {
        e->target = v.kind == K_PtrVar ? (Value*)v.p : (Value*)ptrAddr(v);
        cur = *e->target;
    }
    e->kind = cur.kind;
    switch (cur.kind) {
        case K_Int: { int64_t x = cur.i; memcpy(e->buf.bytes, &x, 8); break; }
        case K_Float: { double d = (double)cur.f; memcpy(e->buf.bytes, &d, 8); break; }
        case K_Bool: e->buf.bytes[0] = cur.i ? 1 : 0; break;
        case K_Char: { int32_t c = (int32_t)cur.i; memcpy(e->buf.bytes, &c, 4); break; }
        default: fatal("A pointer to this kind of value cannot be passed to an extern function.");
    }
    e->raw = e->buf.bytes;
}
FIRE_FN void externPtrFree(ExternPtr* e) {
    Value nv;
    if (!e->target && e->field.kind != K_PtrField) return;
    switch (e->kind) {
        case K_Int: { int64_t x; memcpy(&x, e->buf.bytes, 8); nv = Int(x); break; }
        case K_Float: { double d; memcpy(&d, e->buf.bytes, 8); nv = Float((Real)d); break; }
        case K_Bool: nv = Bool(e->buf.bytes[0] != 0); break;
        case K_Char: { int32_t c; memcpy(&c, e->buf.bytes, 4); nv = Char((uint32_t)c); break; }
        default: return;
    }
    if (e->field.kind == K_PtrField) {
        /* (the number in the unit of the field: what the native function changed it to) */
        const FireFieldPtr* d = fieldPtrOf(e->field);
        if (d->hasUnit && (nv.kind == K_Int || nv.kind == K_Float)) nv.unit = d->unit;
        ptrWrite(e->field, nv);
    }
    else *e->target = nv;
}

/* ---- `Library` (docs/language/18-native-code.md, fire.Standard.LibraryMethods): a native library loaded at run time and its functions by C signature.
 * The system's part is the platform layer's (fire_plat_dlopen, fire_plat_dlsym); a call goes through the thunk the program generated for the signature - one for
 * every text of the program that is a signature (fire_libThunk, NULL for any other). The errors are thrown by the fire code of the class (the same as in the VM). ---- */
/* `release`: the library's `void(void*)` that frees a returned string after it is copied (Get's `release:`; NULL: never freed). */
typedef Value (*FireLibThunk)(void* fn, const Value* args, void* release, OwnList* list);
FIRE_HOST_EXTERN FireLibThunk fire_libThunk(const char* signature);   /* (generated: by the signature without white space) */

/* The signature without white space; 0 when it does not fit. */
FIRE_FN int fire_libSigNorm(Value text, char* out, uint32_t cap) {
    char raw[256];
    uint32_t i, n = 0;
    if (text.kind != K_String || strOf(text)->length >= sizeof raw) return 0;
    strToUtf8(text, raw, sizeof raw);
    for (i = 0; raw[i]; i++) if (raw[i] != ' ' && raw[i] != '\t' && raw[i] != '\r' && raw[i] != '\n') { if (n + 1 >= cap) return 0; out[n++] = raw[i]; }
    out[n] = 0;
    return 1;
}

/* One type of a signature at *p (the grammar of LibraryMethods.Parse): 1 a type, 2 `void` alone, 0 not a type. */
FIRE_FN int fire_libSigType(const char** p) {
    const char* s = *p;
    const char* name = s;
    size_t len;
    long width = -1;
    int depth = 0;
    while (*s >= 'a' && *s <= 'z') s++;
    len = (size_t)(s - name);
    if (*s == '[') {
        char* end;
        width = strtol(s + 1, &end, 10);
        if (end == s + 1 || *end != ']') return 0;
        s = end + 1;
    }
    while (*s == '*') { depth++; s++; }
    *p = s;
    if (len == 4 && memcmp(name, "void", 4) == 0) return width >= 0 ? 0 : depth > 0 ? 1 : 2;
    if ((len == 4 && (memcmp(name, "bool", 4) == 0 || memcmp(name, "char", 4) == 0)) || (len == 6 && memcmp(name, "string", 6) == 0)) return width < 0;
    if (len == 3 && memcmp(name, "int", 3) == 0) return width < 0 || width == 8 || width == 16 || width == 32 || width == 64;
    if (len == 5 && memcmp(name, "float", 5) == 0) return width < 0 || width == 32 || width == 64;
    return 0;
}

/* The number of parameters of a signature (without white space); -1 when it is not one. */
FIRE_FN int fire_libSigArity(const char* s) {
    int n = 0, t = fire_libSigType(&s);
    if (t == 0 || *s++ != '(') return -1;
    if (*s == ')') return s[1] ? -1 : 0;
    for (;;) {
        t = fire_libSigType(&s);
        if (t == 2 && n == 0 && *s == ')') return s[1] ? -1 : 0;   /* `int(void)` */
        if (t != 1) return -1;
        n++;
        if (*s == ',') { s++; continue; }
        if (*s == ')') return s[1] ? -1 : n;
        return -1;
    }
}

/* What Get needs to know of a valid signature (without white space; LibraryMethod.Shape): 1 the result is a pointer, 2 it is a string, 4 a parameter is a pointer. */
FIRE_FN int fire_libSigShape(const char* s) {
    const char* open = strchr(s, '(');
    int shape = 0;
    if (!open) return 0;
    if (open > s && open[-1] == '*') shape |= 1;
    else if (open - s == 6 && memcmp(s, "string", 6) == 0) shape |= 2;
    if (strchr(open, '*')) shape |= 4;
    return shape;
}

/* `__LibCall(id, a, b, c, d)` (LibraryMethods: 1 load, 2 a function's address, 3 the number of parameters of a signature, 4 a call, 5 a fire plugin's classes,
 * 6 the shape of a signature, 7 a NativeHandle's release). */
FIRE_FN Value libCall(Value id, Value a, Value b, Value c, Value d, OwnList* list) {
    char text[512];
    switch ((int)id.i) {
        case 1: {
            void* h;
            if (a.kind != K_String) return Int(0);
            strToUtf8(a, text, sizeof text);
            h = fire_plat_dlopen(text);
            if (!h) {
                /* a fire plugin by its bytecode (`kit.fireplugin`, the VM's): its library next to it */
                size_t n = strlen(text);
#if defined(_WIN32)
                const char* ext = ".dll";
#elif defined(__APPLE__)
                const char* ext = ".dylib";
#else
                const char* ext = ".so";
#endif
                size_t e = strlen(ext);
                bool plugin = n > 11 && strcmp(text + n - 11, ".fireplugin") == 0;
                if (plugin) { memcpy(text + n - 11, ext, e + 1); h = fire_plat_dlopen(text); n = n - 11 + e; }
                /* a fire plugin (its bytecode next to it) that does not load into a program that cannot load plugins: -1, Load says so */
#ifdef FIRE_MODULES
                if (!h && !g_pluginHost)
#else
                if (!h)
#endif
                {
                    if (!plugin && n > e && strcmp(text + n - e, ext) == 0 && n - e + 11 < sizeof text) {
                        FILE* f;
                        memcpy(text + n - e, ".fireplugin", 12);
                        if ((f = fopen(text, "rb")) != NULL) { fclose(f); plugin = true; }
                    }
                    if (plugin) return Int(-1);
                }
#ifdef FIRE_MODULES
                /* a fire plugin that calls a native in C of the program the program does not export (`fire_cn_<function>`): a text, Load throws it */
                if (!h) {
                    const char* why = fire_plat_dlerror();
                    const char* cn = why ? strstr(why, "fire_cn_") : NULL;
                    if (cn) {
                        char t[700];
                        size_t k = 0;
                        cn += 8;
                        while (k < 200 && ((cn[k] >= 'a' && cn[k] <= 'z') || (cn[k] >= 'A' && cn[k] <= 'Z') || (cn[k] >= '0' && cn[k] <= '9') || cn[k] == '_')) k++;
                        snprintf(t, sizeof t, "The plugin library '%s' cannot be loaded: " FIRE_PLUGIN_CNATIVE, text, (int)k, cn);
                        return newStrFromUtf8((const uint8_t*)t, strlen(t), list);
                    }
                }
#endif
            }
            return Int((int64_t)(intptr_t)h);
        }
        case 2:
            if (a.kind != K_Int || b.kind != K_String) return Int(0);
            strToUtf8(b, text, sizeof text);
            return Int((int64_t)(intptr_t)fire_plat_dlsym((void*)(intptr_t)a.i, text));
        case 3: {
            int n;
            if (!fire_libSigNorm(a, text, sizeof text) || (n = fire_libSigArity(text)) < 0) return Int(-1);
            return Int(fire_libThunk(text) ? n : -2);
        }
        case 4: {
            FireLibThunk thunk;
            Arr* args;
            int n;
            if (!fire_libSigNorm(b, text, sizeof text) || !(thunk = fire_libThunk(text))) return fireError("LibraryException", "The signature of a native function is not known to this native build.");
            n = fire_libSigArity(text);
            args = c.kind == K_Array ? arrOf(c) : NULL;
            if (!args || (int)args->length != n) {
                char t[160];
                snprintf(t, sizeof t, "The function expects %d argument(s), got %d.", n, args ? (int)args->length : 0);
                return fireError("ArgumentException", t);
            }
            return thunk((void*)(intptr_t)a.i, arrItems(args), d.kind == K_Int ? (void*)(intptr_t)d.i : NULL, list);
        }
        case 5: {
            /* a fire plugin (it exports fire_module_info): its classes registered - an array of their names; undefined: no fire plugin; a string: why it does not fit */
            const void* info = a.kind == K_Int ? fire_plat_dlsym((void*)(intptr_t)a.i, "fire_module_info") : NULL;
            if (!info) return Undef();
#ifdef FIRE_MODULES
            {
                Value r = fireRegisterPlugin((const FirePlugin*)info, list);
                /* (refused - before anything of it was registered: the library goes again, so that a new build at the same path is loaded anew; dlopen would
                 * hand back this one while it is open) */
                if (r.kind == K_String) fire_plat_dlclose((void*)(intptr_t)a.i);
                return r;
            }
#else
            return Int(-1);   /* (this program cannot load fire plugins: not built with modules) */
#endif
        }
        case 8: {
            /* lib.Unload() of a fire plugin (the prelude asks only for one) */
            const void* info = a.kind == K_Int ? fire_plat_dlsym((void*)(intptr_t)a.i, "fire_module_info") : NULL;
            if (!info) { static const char t[] = "The library is no fire plugin: only a fire plugin can be unloaded."; return newStrFromUtf8((const uint8_t*)t, sizeof t - 1, list); }
#ifdef FIRE_MODULES
            return firePluginUnload((const FirePlugin*)info, list);
#else
            return Undef();
#endif
        }
        case 6:
            if (!fire_libSigNorm(a, text, sizeof text) || fire_libSigArity(text) < 0) return Int(0);
            return Int(fire_libSigShape(text));
        case 7:
            /* a NativeHandle is destroyed (its destructor runs once): the library's own function frees its pointer */
            if (a.kind == K_Int && a.i != 0 && b.kind == K_Int) ((void (*)(void*))(intptr_t)a.i)((void*)(intptr_t)b.i);
            return Undef();
        default: fatal("__LibCall: unknown function");
    }
}

/* `print(value)`: writes the text of the value (Value.ToString(), or its ToString() method) and a line break. */
FIRE_FN Value print(Value v, OwnList* list) {
    Piece p;
    pieceOf(v, &p, list);
    if (FIRE_UNLIKELY(g_unwind.active)) return Undef();   /* ToString() threw */
    writeUtf16(p.p, p.n, stdout);
#ifdef FIRE_DEBUG_CONSOLE_CAPTURE
    if (g_dbgConsole) fire_conWrite("\n", 1, 1, stdout); else
#endif
    fputc('\n', stdout);
    return Undef();
}

#ifdef FIRE_THREADS
/* ---------------------------------------------------------------------------------------------------------------------
 * Fire threads (docs/spec/THREADING_DESIGN.md): `fire { }` starts a real thread. All fire code runs while the thread holds the GIL (a fair ticket lock); a thread
 * gives it up when it waits (sync, process, Sleep) and now and then at a safe point, so the ownership structures, the handle table and the reference counts
 * never see two threads at once. The mutexes and condition variables are set up by fire_threadsInit() (called by the generated main before anything else).
 * --------------------------------------------------------------------------------------------------------------------- */

/* ---- small containers of the threads section (C has none): a map from pointers to pointers, a growing array, a ring queue ---- */
typedef struct PtrMap { void** keys; void** vals; uint32_t cap, count; } PtrMap;
FIRE_FN uint32_t ptrMapHash(const void* p) { return (uint32_t)(((uintptr_t)p >> 4) * 2654435761u); }
/* The slot of the value of `key`, null when the key is not in the map. */
FIRE_FN void** ptrMapFind(PtrMap* m, const void* key) {
    uint32_t k;
    if (!m->cap) return NULL;
    k = ptrMapHash(key) & (m->cap - 1);
    while (m->keys[k]) { if (m->keys[k] == key) return &m->vals[k]; k = (k + 1) & (m->cap - 1); }
    return NULL;
}
FIRE_FN void ptrMapPut(PtrMap* m, void* key, void* val);
FIRE_FN void ptrMapGrow(PtrMap* m) {
    PtrMap old = *m;
    uint32_t i;
    m->cap = old.cap ? old.cap * 2 : 16;
    m->count = 0;
    m->keys = (void**)fire_calloc(m->cap, sizeof(void*));
    m->vals = (void**)fire_calloc(m->cap, sizeof(void*));
    if (!m->keys || !m->vals) allocFailed();
    for (i = 0; i < old.cap; i++) if (old.keys[i]) ptrMapPut(m, old.keys[i], old.vals[i]);
    free(old.keys);
    free(old.vals);
}
FIRE_FN void ptrMapPut(PtrMap* m, void* key, void* val) {
    void** slot = ptrMapFind(m, key);
    uint32_t k;
    if (slot) { *slot = val; return; }
    if ((m->count + 1) * 2 > m->cap) ptrMapGrow(m);
    k = ptrMapHash(key) & (m->cap - 1);
    while (m->keys[k]) k = (k + 1) & (m->cap - 1);
    m->keys[k] = key;
    m->vals[k] = val;
    m->count++;
}
/* Removes the key (linear probing: the entries behind it move up so that no lookup stops at the hole). */
FIRE_FN void ptrMapRemove(PtrMap* m, const void* key) {
    uint32_t i, j, mask;
    if (!m->cap) return;
    mask = m->cap - 1;
    i = ptrMapHash(key) & mask;
    while (m->keys[i] && m->keys[i] != key) i = (i + 1) & mask;
    if (!m->keys[i]) return;
    m->keys[i] = NULL;
    m->count--;
    for (j = (i + 1) & mask; m->keys[j]; j = (j + 1) & mask) {
        uint32_t home = ptrMapHash(m->keys[j]) & mask;
        /* the entry at j may move to i when its home is not in (i, j] (cyclically) */
        bool between = i <= j ? (home > i && home <= j) : (home > i || home <= j);
        if (!between) {
            m->keys[i] = m->keys[j]; m->vals[i] = m->vals[j];
            m->keys[j] = NULL;
            i = j;
        }
    }
}

/* A growing array of pointers. */
typedef struct PtrVec { void** items; uint32_t count, cap; } PtrVec;
FIRE_FN void ptrVecPush(PtrVec* v, void* p) {
    v->items = (void**)fire_growPush(v->items, &v->count, &v->cap, sizeof(void*));
    v->items[v->count++] = p;
}

/* ---- Lent records (docs/ROADMAP_TASKS.md step 9): `ch.Send(r)` of a record without a word lends it - its owner keeps it, the receivers read it in their
 * threads (nobody can change it). g_lentOwner: the lent records that live, each with its owner's strand (FIRE_LENT_STRAND) - only the owner
 * moves one (`take`); NULL: handed on (the readers' references are dead). When the owner destroys one, its next use anywhere is the DestroyedException; a
 * read that is under way in another thread ends first. Without the GIL that needs the epochs: the memory of a destroyed lent record (a grave) goes only
 * when every strand that reads lent records (a LentReader: it joined when it received one) has passed a safe point or waits since. A read is a check of
 * the generation and the access right after it - no safe point between them - and a reader announces the epoch at its safe points. */
extern FIRE_RT_DATA fire_mutex g_lentM;
extern FIRE_RT_DATA PtrMap g_lentOwner;
/* What has to happen when the lending of a record ends - it dies or its owner moves it: a text goes into a channel (a Net.Channel tells the other side;
 * `__chan_watch`). g_lentWatch: record -> its LentWatch list (under g_lentM). */
typedef struct LentWatch { void* node; Value text; struct LentWatch* next; } LentWatch;
extern FIRE_RT_DATA PtrMap g_lentWatch;
FIRE_FN void lentWatchFire(LentWatch* w);
#ifdef FIRE_NO_GIL
/* (sequentially consistent operations - a store of a reader before its load of the epoch, the epoch's step before the scan of the readers - not
 * fences: ThreadSanitizer understands them) */
#if defined(__GNUC__) || defined(__clang__)
#define lentLoadSC(a) __atomic_load_n(&(a)->v, __ATOMIC_SEQ_CST)
#define lentStoreSC(a, x) __atomic_store_n(&(a)->v, (uint32_t)(x), __ATOMIC_SEQ_CST)
#define lentAddSC(a, x) __atomic_fetch_add(&(a)->v, (uint32_t)(x), __ATOMIC_SEQ_CST)
#else
#define lentLoadSC(a) fire_atomic_loadAcquire(a)   /* (the Interlocked and lock-prefixed operations are full barriers) */
#define lentStoreSC(a, x) ((void)fire_atomic_exchange(a, (uint32_t)(x)))
#define lentAddSC(a, x) fire_atomic_addAcqRel(a, (uint32_t)(x))
#endif
typedef struct LentReader { fire_atomic32 seen; struct LentReader* next; } LentReader;   /* seen: the epoch it announced last, 0 while it waits */
/* (a grave: a lent record, or a buffer - see "Global buffers" at bufRetire) */
typedef struct LentGrave { Owned* o; uint32_t epoch; struct LentGrave* next; } LentGrave;
extern FIRE_RT_DATA fire_atomic32 g_lentEpoch, g_lentGraveN, g_lentReaderN;
extern FIRE_RT_DATA LentReader* g_lentReaders;
extern FIRE_RT_DATA LentGrave* g_lentGraves;
/* (its memory: like batchEnd - of a buffer: like destroyLeaf) */
FIRE_FN void lentFree(Owned* h) {
    if (h->okind == O_Buffer) {
        slotRelease(h);
        dataFree(h);
        return;
    }
    {
        Obj* o = (Obj*)h;
        Value* f = objFields(o);
        uint32_t i;
        for (i = 0; i < o->nfields; i++) release(f[i]);   /* (its strings are counted atomically: lentMark) */
        slotRelease(&o->h);
#ifndef FIRE_KEEP_DESTROYED
        objExtFree(o);
        objMemFree(o, objMemSize(o));
#endif
    }
}
/* Frees the graves no reader can still be looking at (any strand; `all`: the readers are gone - the end of the program). */
FIRE_FN void lentReclaim(bool all) {
    LentGrave* free_ = NULL;
    LentGrave** p;
    LentReader* r;
    uint32_t oldest = 0;   /* the oldest epoch a reader announced (0: none reads) */
    if (!fire_atomic_load(&g_lentGraveN)) return;
    fire_mutex_lock(&g_lentM);
    if (!all)
        for (r = g_lentReaders; r; r = r->next) {
            uint32_t e = lentLoadSC(&r->seen);
            if (e && (!oldest || (int32_t)(e - oldest) < 0)) oldest = e;
        }
    /* (the list is ordered: a grave gets its epoch and goes in front under g_lentM - the first one that may go and all behind it may go) */
    for (p = &g_lentGraves; *p && oldest && (int32_t)(oldest - (*p)->epoch) < 0;) p = &(*p)->next;
    free_ = *p;
    *p = NULL;
    {
        LentGrave* g;
        uint32_t n = 0;
        for (g = free_; g; g = g->next) n++;
        if (n) fire_atomic_add(&g_lentGraveN, (uint32_t)0 - n);
    }
    fire_mutex_unlock(&g_lentM);
    while (free_) { LentGrave* next = free_->next; lentFree(free_->o); free(free_); free_ = next; }
}
/* A reader at a safe point (and when it joins, and after a wait): from now on it sees every record destroyed before - it holds none of the older ones.
 * Not while a native of a package that got something of the shared domain runs below (g_natDom: a callback of it, a wait in it): the native may still
 * hold the address of a buffer of the domain - its memory has to wait for the native. */
FIRE_FN void lentAnnounce(void) {
    LentReader* r = g_lentRd;
    uint32_t e;
    if (g_natDom && lentLoadSC(&r->seen) != 0) return;
    do {
        e = lentLoadSC(&g_lentEpoch);
        lentStoreSC(&r->seen, e);
    } while (lentLoadSC(&g_lentEpoch) != e);
    if (fire_atomic_load(&g_lentGraveN)) lentReclaim(false);
}
/* (a reader that waits reads nothing meanwhile) */
FIRE_FN void lentQuiet(void) { if (!g_natDom) lentStoreSC(&g_lentRd->seen, 0); }
#define FIRE_LENT_SAFE() do { if (FIRE_UNLIKELY(g_lentRd != NULL)) lentAnnounce(); } while (0)
#define FIRE_LENT_QUIET() do { if (FIRE_UNLIKELY(g_lentRd != NULL)) lentQuiet(); } while (0)
/* This strand reads lent records from now on (before it looks at the first one). */
FIRE_FN void lentJoin(void) {
    LentReader* r;
    if (g_lentRd) return;
    r = (LentReader*)fire_calloc(1, sizeof(LentReader));
    if (!r) allocFailed();
    fire_mutex_lock(&g_lentM);
    r->next = g_lentReaders;
    g_lentReaders = r;
    fire_atomic_add(&g_lentReaderN, 1);
    fire_mutex_unlock(&g_lentM);
    g_lentRd = r;
    lentAnnounce();
}
/* (the end of a strand) */
FIRE_FN void lentLeave(void) {
    LentReader* r = g_lentRd;
    LentReader** p;
    if (!r) { lentReclaim(false); return; }   /* (the main program at the end: the threads are gone, so are their readers) */
    g_lentRd = NULL;
    fire_mutex_lock(&g_lentM);
    for (p = &g_lentReaders; *p; p = &(*p)->next) if (*p == r) { *p = r->next; break; }
    fire_atomic_add(&g_lentReaderN, (uint32_t)-1);
    fire_mutex_unlock(&g_lentM);
    free(r);
    lentReclaim(false);
}
#else
#define FIRE_LENT_SAFE() ((void)0)
#define FIRE_LENT_QUIET() ((void)0)
FIRE_FN void lentJoin(void) {}
FIRE_FN void lentLeave(void) {}
#endif
/* (who a strand is: the address of a variable of its state - its own for every strand, a task too) */
#define FIRE_LENT_STRAND() ((void*)&g_unwind)
/* Is this a lent record (the map: under g_lentM)? */
FIRE_FN bool lentIs(Value v) {
    bool lent;
    if (!fire_atomic_load(&g_lentCount) || v.kind != K_Class || !leafAlive(v)) return false;
    fire_mutex_lock(&g_lentM);
    lent = ptrMapFind(&g_lentOwner, asObj(v)) != NULL;
    fire_mutex_unlock(&g_lentM);
    return lent;
}
/* `ch.Send(r)` of a record without a word: r and the records it holds are lent - its strings and lambdas are counted atomically from now on (other
 * threads count them too). The owner is this strand, unless one lent it before. */
FIRE_FN void lentMarkObj(Obj* o) {
    Value* f = objFields(o);
    uint32_t i;
    void** have = ptrMapFind(&g_lentOwner, o);
    if (have) { if (!*have) *have = FIRE_LENT_STRAND(); return; }
    ptrMapPut(&g_lentOwner, o, FIRE_LENT_STRAND());
    fire_atomic_add(&g_lentCount, 1);
    for (i = 0; i < o->nfields; i++) {
        Value x = f[i];
#ifdef FIRE_STR_CROSS
        if (isRef(x) && refOf(x)->rc != IMMORTAL && !(refOf(x)->type & R_SHARED)) refShareSlow(refOf(x));
#endif
        if (x.kind == K_Class && leafAlive(x) && g_classDescs[asObj(x)->cls].recEq) lentMarkObj(asObj(x));
    }
}
FIRE_FN void lentMark(Value v) {
    fire_mutex_lock(&g_lentM);
    lentMarkObj(asObj(v));
    fire_mutex_unlock(&g_lentM);
}
/* A record lent to this strand by another one (the owner's ownership: ownedOf). */
FIRE_FN bool lentForeign(Value v) {
    void** owner;
    bool foreign;
    if (!g_classDescs[asObj(v)->cls].recEq) return false;
    fire_mutex_lock(&g_lentM);
    owner = ptrMapFind(&g_lentOwner, asObj(v));
    foreign = owner && *owner && *owner != FIRE_LENT_STRAND();
    fire_mutex_unlock(&g_lentM);
    return foreign;
}
/* `take r` of a lent record: only its owner (anyone once it was handed on). */
FIRE_FN bool lentTakeOk(Value v) {
    void** owner;
    bool ok = true;
    if (!fire_atomic_load(&g_lentCount) || v.kind != K_Class || !leafAlive(v) || !g_classDescs[asObj(v)->cls].recEq) return true;
    fire_mutex_lock(&g_lentM);
    owner = ptrMapFind(&g_lentOwner, asObj(v));
    if (owner && *owner && *owner != FIRE_LENT_STRAND()) ok = false;
    fire_mutex_unlock(&g_lentM);
    return ok;
}
/* (`fire handover`, a Send with `take`: the parts get the next generation - the lent ones are no reader's any more; they stay in the map for their memory) */
FIRE_FN void lentHandedOn(Owned* const* parts, uint32_t count) {
    uint32_t i;
    LentWatch* fired = NULL;
    if (!fire_atomic_load(&g_lentCount)) return;
    fire_mutex_lock(&g_lentM);
    for (i = 0; i < count; i++) if (parts[i]->okind == O_Object) {
        void** owner = ptrMapFind(&g_lentOwner, parts[i]);
        void** watch = ptrMapFind(&g_lentWatch, parts[i]);
        if (owner) *owner = NULL;
        if (watch) {
            LentWatch* w = (LentWatch*)*watch;
            ptrMapRemove(&g_lentWatch, parts[i]);
            while (w) { LentWatch* next = w->next; w->next = fired; fired = w; w = next; }
        }
    }
    fire_mutex_unlock(&g_lentM);
    while (fired) { LentWatch* next = fired->next; lentWatchFire(fired); fired = next; }
}
/* The end of a lent record's batch (batchEnd): false when it is not lent (it is freed as usual). Without the GIL: dead now, freed when no reader can be
 * looking at it any more; with the GIL nobody reads it while this runs - freed right away. */
FIRE_FN bool lentRetire(Obj* o) {
    void** watch;
    LentWatch* fired = NULL;
    fire_mutex_lock(&g_lentM);
    if (!ptrMapFind(&g_lentOwner, o)) { fire_mutex_unlock(&g_lentM); return false; }
    ptrMapRemove(&g_lentOwner, o);
    if ((watch = ptrMapFind(&g_lentWatch, o)) != NULL) { fired = (LentWatch*)*watch; ptrMapRemove(&g_lentWatch, o); }
    while (fired) { LentWatch* next = fired->next; fire_mutex_unlock(&g_lentM); lentWatchFire(fired); fire_mutex_lock(&g_lentM); fired = next; }
#ifdef FIRE_NO_GIL
    {
        LentGrave* g = (LentGrave*)fire_malloc(sizeof(LentGrave));
        if (!g) { fire_mutex_unlock(&g_lentM); allocFailed(); }
#ifdef FIRE_SLOTS   /* (#performance: no handles - nothing is checked) */
        {
            FireGen gen = (FireGen)((slotGenGet(o->h.slot) + 1) & FIRE_GEN_MASK);
            slotGenSet(o->h.slot, gen);   /* (dead: every reader that looks from now on sees it) */
            slotBornSet(o->h.slot, gen);
        }
#endif
        fire_atomic_addAcqRel(&g_lentCount, (uint32_t)-1);   /* (after the generation: a strand that sees the count drop sees it dead) */
        g->o = &o->h;
        g->epoch = lentAddSC(&g_lentEpoch, 1) + 1;
        g->next = g_lentGraves;
        g_lentGraves = g;
        fire_atomic_add(&g_lentGraveN, 1);
        fire_mutex_unlock(&g_lentM);
        lentReclaim(false);
        return true;
    }
#else
    fire_atomic_add(&g_lentCount, (uint32_t)-1);
    fire_mutex_unlock(&g_lentM);
    return false;
#endif
}

/* ---- Global buffers: shared memory (docs/language/15-threads-and-actors.md "Global buffers: shared memory", THREADING_DESIGN 7.1).
 * A buffer of the shared domain - a global one, one in a field of an object of the globals or in an array of them, and any buffer the main program
 * destroys - is read and written by every thread without the lock of the globals and without sections: an access is the check of its generation
 * (leafAlive), the bounds and the byte(s) right after it, with no safe point in between (the generated code, arrayGet/arraySet, ptrRead/ptrWrite, the
 * copies). The elements are not protected - a race gives old or mixed bytes, as in C - but the memory is: when such a buffer is destroyed (`delete`,
 * a reassignment that destroys the old value, the end of its owner) while fire threads run, it is dead at once for everybody (the generation: the next
 * access anywhere is the DestroyedException), but its memory is a grave of the epochs of the lent records - freed when every fire strand (they are all
 * readers, lentJoin in threadRecBegin) has passed a safe point or waits since. What holds the address of the bytes longer than one access is covered too:
 *   - a native of a package that gets a buffer of the domain runs with the read side of the lock (fire_natArg: the flag) - the main program, which
 *     destroys, holds the write side meanwhile; a callback or a wait in the native does not announce an epoch (g_natDom), so the memory waits for it;
 *   - `inline c` and extern functions, the runtime's own loops over a buffer (copies, conversions, Utf8, ...) have no safe point inside: the epoch;
 *   - a `ref b[i]` pointer is checked (generation, bounds) at each use, like an element.
 * The cheapest correct choice: an element access costs nothing more (no lock, no count, no fence); a fire thread pays its announcement every 4096
 * safe points and at its waits (3 atomic operations), the destroyer one grave (a malloc and the lock of the graves) - only while fire threads run, and
 * only the main program's buffers and those of the domain (a thread's own buffers are no other thread's: they go at once). With the GIL nobody reads
 * while the destroyer runs: freed at once. */
#ifdef FIRE_NO_GIL
FIRE_FN bool bufRetire(Owned* o) {
    LentGrave* g;
    uint32_t n;
    if (!fire_atomic_loadAcquire(&g_lentReaderN)) return false;   /* (no fire strand runs: nobody can be in an access) */
    if (g_isThread && !(o->flags & 64) && !fire_atomic_loadAcquire(&g_lentCount)) return false;   /* (64: F_SHARED. A thread's own buffer is no other thread's - but a lent record may hold one) */
    g = (LentGrave*)fire_malloc(sizeof(LentGrave));
    if (!g) allocFailed();
#ifdef FIRE_SLOTS
    {
        FireGen gen = (FireGen)((slotGenGet(o->slot) + 1) & FIRE_GEN_MASK);
        slotGenSet(o->slot, gen);   /* (dead: every access that looks from now on sees it; the slot is free with the memory - lentFree) */
        slotBornSet(o->slot, gen);
    }
#endif
    g->o = o;
    fire_mutex_lock(&g_lentM);
    g->epoch = lentAddSC(&g_lentEpoch, 1) + 1;
    g->next = g_lentGraves;
    g_lentGraves = g;
    n = fire_atomic_add(&g_lentGraveN, 1) + 1;
    fire_mutex_unlock(&g_lentM);
    /* (the readers reclaim at their announcements; the destroyer only now and then - a main program that replaces a buffer in a loop must not walk the
     * graves of a thread that is slow to announce every time) */
    if ((n & 31u) == 0) lentReclaim(false);
    return true;
}
#endif

/* ---- the GIL ---- */
/* (a ticket lock: a waiter waits on the condition of its ticket's slot, a release wakes the slot of the next ticket only - one condition for all of
 * them woke every waiting thread at each hand-over, with dozens of fire threads the GIL went round in the kernel: 30 parallel requests of
 * Http.AppServer took 0.9 s in futex calls instead of 0.1 s) */
#ifdef FIRE_PLAT_PARALLEL
#define FIRE_GIL_SLOTS 64
#else
#define FIRE_GIL_SLOTS 1
#endif
typedef struct Gil { fire_mutex m; fire_cond cv[FIRE_GIL_SLOTS]; uint64_t next, serving; } Gil;
extern FIRE_RT_DATA Gil g_gil;
extern FIRE_RT_DATA fire_atomic32 g_gilWaiting;

#ifdef FIRE_NO_GIL
/* (docs/ROADMAP_TASKS.md step 1: fire code runs on all cores - the hand-over points of the GIL stay the safe points, the GIL itself is gone;
 * what it protected has locks of its own. Being built step by step: until step 1g this switch is for the tests under ThreadSanitizer only.)
 *
 * The lock of the globals (step 1e) takes the place of the GIL for the shared domain - the global variables, static fields and objects of the main
 * program's global scope, which fire threads read directly. It has a write side and a read side:
 *   - the main program holds the write side while it runs: from its start (gilAcquire) to every wait (gilRelease ... gilAcquire around blockUntil and the
 *     blocking natives); at its safe points (gilYield) it lets the threads that wait to read in, and goes on when they have let go;
 *   - a fire thread takes the read side when it first touches the shared domain (FIRE_DOM_TOUCH, FIRE_DOM_READ) and lets go of it at its next safe point or
 *     wait - threads read side by side, and a thread that never touches the domain never waits for it. A safe point lets go of it now and then (g_tick) -
 *     the next one at once when someone waits for the readers to leave (ATTN_DOM: the main program at a safe point or back from a wait or a
 *     native, a section);
 *     the call of a native that gets nothing of the shared domain lets go of it too (fire_natBegin): a long native holds nobody up.
 *     What a thread reads out of the domain is its own from then on, with or without the read side: a number is a copy, a string or a lambda gets a
 *     count of the thread's (FIRE_DOM_TAKE, FIRE_DOM_LOAD - in a global, a static field, a field or an element of the domain's objects and arrays),
 *     an object or array is a handle that every access checks again under the read side;
 *   - a section (a change of the domain by a thread, granted by the waiting main program) holds the write side alone.
 * The order of the locks: the lock of the globals before the lock of a package (FIRE_PKG_ENTER). A strand may hold a package's lock without the globals'
 * (a native that got nothing of the shared domain) - then it gives the package's lock back before it waits for the globals' (domReadEnter in a callback of
 * the native, domWriterEnter, gilYield, strandAcquire, the main program in gilYield/fire_awayEnd): nobody waits for the globals with a package's lock in
 * the hand, so whoever waits for a package's lock with the globals' in the hand waits for a native that ends (or lets go) without them. */
typedef struct DomLock { fire_mutex m; fire_cond cv; int32_t readers, writersWaiting; fire_atomic32 readersWaiting, away; bool mainIn, mainWaiting, writer; } DomLock;
extern FIRE_RT_DATA DomLock g_dom;
/* (a compare-and-swap of a word - only here, without the GIL, where the compiler has atomics) */
static inline bool fire_domCas(fire_atomic32* a, uint32_t expected, uint32_t desired) {
#if defined(__GNUC__) || defined(__clang__)
    return __atomic_compare_exchange_n(&a->v, &expected, desired, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
#elif defined(_MSC_VER)
    return (uint32_t)_InterlockedCompareExchange((volatile long*)&a->v, (long)desired, (long)expected) == expected;
#else
    return fire_atomic_cas32(a, expected, desired) == expected;
#endif
}
/* The main program is away in a native of a package (fire_awayBegin, g_dom.away 1): a thread that waits for the lock of the globals takes the main program's
 * place (2) - the native does not touch the shared domain; the main program, back, waits for it as after a wait (fire_awayEnd). Under g_dom.m. */
static inline bool domLendMain(void) {
    if (!g_dom.mainIn || g_dom.mainWaiting || !fire_domCas(&g_dom.away, 1, 2)) return false;
    g_dom.mainIn = false;
    return true;
}
/* (someone waits for the readers to leave: they do at their next safe point - pollSlow - instead of when their tick runs out. Under g_dom.m.) */
extern FIRE_RT_DATA fire_atomic32 g_attn;
#define FIRE_ATTN_DOM 16u   /* (ATTN_DOM) */
/* (a task runs on the main program's thread while the main program waits - homeRun: that task, and only it, has the bit in its mask and looks at every safe
 * point whether the main program wants its thread back - fire_homePoll) */
#define FIRE_ATTN_HOME 32u   /* (ATTN_HOME) */
static inline void domReadersAsk(void) { if (g_dom.readers > 0) fire_atomic_or(&g_attn, FIRE_ATTN_DOM); }
static inline void domReadersAsked(void) { if (fire_atomic_load(&g_attn) & FIRE_ATTN_DOM) fire_atomic_and(&g_attn, ~FIRE_ATTN_DOM); }
/* Takes the read side. `held`: the lock of a package this thread holds (not null: it runs a callback of a native that got nothing of the shared domain) -
 * given back before the thread waits here and taken again with the read side in the hand (the order of the locks, see DomLock). */
FIRE_FN void domReadTake(fire_mutex* held) {
    bool dropped = false;
    fire_mutex_lock(&g_dom.m);
    fire_atomic_add(&g_dom.readersWaiting, 1);
    while (g_dom.mainIn || g_dom.mainWaiting || g_dom.writer) {
        if (domLendMain()) continue;
        if (held && !dropped) { fire_mutex_unlock(held); dropped = true; }
        fire_cond_wait(&g_dom.cv, &g_dom.m);
    }
    fire_atomic_add(&g_dom.readersWaiting, (uint32_t)-1);
    g_dom.readers++;
    fire_cond_notifyAll(&g_dom.cv);
    fire_mutex_unlock(&g_dom.m);
    g_domReader = 2;
    g_domHeld = 1;
    if (dropped) fire_mutex_lock(held);
}
FIRE_COLD FIRE_FN void domReadEnter(void) { if (g_domHeld) g_domReader = 2; else domReadTake(g_pkgHeld); }
FIRE_FN void domReadLeave(void) {
    if (!g_domHeld) return;
    fire_mutex_lock(&g_dom.m);
    if (--g_dom.readers == 0) fire_cond_notifyAll(&g_dom.cv);
    fire_mutex_unlock(&g_dom.m);
    g_domHeld = 0;
    g_domReader = 1;
}
FIRE_FN void domMainEnter(void) {
    fire_mutex_lock(&g_dom.m);
    g_dom.mainWaiting = true;
    domReadersAsk();
    while (g_dom.readers > 0 || g_dom.writer || g_dom.writersWaiting > 0) fire_cond_wait(&g_dom.cv, &g_dom.m);
    domReadersAsked();
    g_dom.mainWaiting = false;
    g_dom.mainIn = true;
    fire_mutex_unlock(&g_dom.m);
}
FIRE_FN void domMainLeave(void) {
    fire_mutex_lock(&g_dom.m);
    g_dom.mainIn = false;
    fire_cond_notifyAll(&g_dom.cv);
    fire_mutex_unlock(&g_dom.m);
}
/* (the main program at a safe point: the threads that wait to read get in - all of them - then it waits until they have let go) */
FIRE_COLD FIRE_FN void domMainYield(void) {
    fire_mutex_lock(&g_dom.m);
    g_dom.mainIn = false;
    fire_cond_notifyAll(&g_dom.cv);
    while (fire_atomic_load(&g_dom.readersWaiting) > 0 && !g_dom.writer) fire_cond_wait(&g_dom.cv, &g_dom.m);
    g_dom.mainWaiting = true;
    domReadersAsk();
    while (g_dom.readers > 0 || g_dom.writer) fire_cond_wait(&g_dom.cv, &g_dom.m);
    domReadersAsked();
    g_dom.mainWaiting = false;
    g_dom.mainIn = true;
    fire_mutex_unlock(&g_dom.m);
}
/* A section: the thread holds the write side alone (the main program waits for the section, the other threads have let go). In a callback of a native
 * the package's lock goes back while the thread waits for the others to let go (the order of the locks, see DomLock). */
FIRE_FN void domWriterEnter(void) {
    fire_mutex* held = g_pkgHeld;
    bool dropped = false;
    domReadLeave();
    fire_mutex_lock(&g_dom.m);
    g_dom.writersWaiting++;
    while (g_dom.mainIn || g_dom.readers > 0 || g_dom.writer) {
        if (domLendMain()) continue;
        if (held && !dropped) { fire_mutex_unlock(held); dropped = true; }
        domReadersAsk();
        fire_cond_wait(&g_dom.cv, &g_dom.m);
    }
    domReadersAsked();
    g_dom.writersWaiting--;
    g_dom.writer = true;
    fire_mutex_unlock(&g_dom.m);
    g_domReader = 2;
    if (dropped) fire_mutex_lock(held);
}
extern FIRE_RT_DATA fire_atomic32 g_domChanges;   /* (see FIRE_DOM_STALE) */
FIRE_FN void domWriterLeave(void) {
    fire_atomic_add(&g_domChanges, 1);   /* (a section may have changed or destroyed what the main program knows - FIRE_DOM_STALE) */
    fire_mutex_lock(&g_dom.m);
    g_dom.writer = false;
    fire_cond_notifyAll(&g_dom.cv);
    fire_mutex_unlock(&g_dom.m);
    g_domReader = 1;
}
/* The natives of a package (step 1f): one thread at a time per package - its lock, held while one of its natives runs, given back with the GIL's points
 * (a native that waits, a callback into fire code that reaches a safe point or has to wait for the lock of the globals). A package that says it is thread
 * safe (`"threadSafe": true` in its manifest) has no lock.
 * The lock of the globals and a native (fire_natBegin ... fire_natEnd around the call, outside the package's lock): a thread whose native gets something
 * that is of the shared domain or may lead into it - fire_natArg says no for an argument - holds the read side while the native runs (it reads without
 * asking); a thread whose native gets nothing of the kind does not take the read side for it, and lets go of it - the main program and the sections do not wait for the native, and the threads that do not use the package wait for nothing.
 * The main program goes away for a native that gets nothing of the shared domain (fire_awayBegin). The order of the locks is the globals' first (see DomLock); a strand that waits for a package's lock with the globals'
 * in the hand waits for a native of another strand that has no need of them. */
FIRE_FN void fire_awayBegin(void);
FIRE_FN void fire_awayEnd(void);
/* (may a thread's native run without the read side with this argument: nothing that is of the shared domain or may refer into it - a number, a string
 * or a lambda (the thread's own, or one it read from the domain and took - FIRE_DOM_TAKE; the call of a lambda is fire code: that takes the read
 * side itself), a buffer or an array of numbers of the thread's
 * own; not an object or an array of anything else, whose fields and elements the native may follow, and no pointer) */
extern FIRE_RT_DATA OwnList* g_domainRoot;
FIRE_FN bool fire_natArg(Value v) {
    if (v.kind == K_Buffer || v.kind == K_Array) {
        Owned* o = ownedOf(v);
        if (o == NULL || (FIRE_FLAGS_READ(o) & 64)) return false;   /* (64: F_SHARED, the shared domain) */
        /* (a buffer of the globals carries the flag since the domain marks it; what the global scope or an object of the domain owns is of the domain anyway) */
        if (o->owner && (o->owner == g_domainRoot || (o->owner->holder && (FIRE_FLAGS_READ(o->owner->holder) & 64)))) return false;
        return v.kind == K_Buffer || (((Arr*)o)->typed != NULL && ((Arr*)o)->typed->elem >= E_I8 && ((Arr*)o)->typed->elem <= E_U8);
    }
    /* (a string or lambda, also one of the shared domain: the thread took a count of its own when it read it - FIRE_DOM_TAKE; the call of a lambda
     * is fire code, which takes the read side itself) */
    return v.kind != K_Class && v.kind != K_PtrVar && v.kind != K_PtrByte && v.kind != K_PtrElem && v.kind != K_PtrField;
}
/* Before a native of a package; `freeOfDomain`: for the main program no argument is of the shared domain (fire_awayArg), for a thread none may lead into
 * it (fire_natArg). What fire_natEnd gets: 1 the main program went away, 2 this thread's native keeps the read side. */
FIRE_FN int fire_natBegin(bool freeOfDomain) {
    if (!g_isThread) { if (!freeOfDomain) return 0; fire_awayBegin(); return 1; }
    if (freeOfDomain) {
        /* (not in a callback of a native that reads the domain: that one goes on after this. What the thread read from the domain before and still has
         * in a temporary stays valid without the read side: a string or lambda is its own by a count - FIRE_DOM_TAKE - and an object or array is
         * looked at again, with the read side, by whatever touches it next - as after any safe point) */
        if (!g_natDom && g_domHeld) domReadLeave();
        return 0;
    }
    if (g_domReader == 1) domReadEnter();
    if (g_natDom) return 0;
    g_natDom = 1;
    return 2;
}
#ifdef FIRE_TASKS
FIRE_FN void fire_homeNatEnd(void);
#endif
FIRE_FN void fire_natEnd(int state) {
    if (state == 1) fire_awayEnd();
    else if (state == 2) g_natDom = 0;
#ifdef FIRE_TASKS
    /* (a task on the main program's thread after a native - which may have taken long: the main program's time may have come) */
    if (FIRE_UNLIKELY(fire_atomic_load(&g_attn) & FIRE_ATTN_HOME) && (g_attnMask & FIRE_ATTN_HOME)) fire_homeNatEnd();
#endif
}
FIRE_FN fire_mutex* pkgEnter(fire_mutex* m) {
    fire_mutex* prev = g_pkgHeld;
    if (prev == m) return prev;
    fire_mutex_lock(m);
    g_pkgHeld = m;
    return prev;
}
FIRE_FN void pkgLeave(fire_mutex* m, fire_mutex* prev) {
    if (prev == m) return;
    fire_mutex_unlock(m);
    g_pkgHeld = prev;
}
#define FIRE_PKG_ENTER(m) fire_mutex* pkPrev_ = pkgEnter(&(m));
#define FIRE_PKG_LEAVE(m) pkgLeave(&(m), pkPrev_);
#ifdef FIRE_MODULES
/* A program of modules (linkage static/shared, a plugin): the natives of a package may be called from several modules, each built for itself (and cached
 * across programs) - none can number the packages for the others. So the lock of a package is the runtime's, by the import key: the first call of a module
 * looks it up (fire_pkgLockIndex: one entry per key, under g_registryM, never moved) and keeps its number (1-based) in a word of its own
 * (`static fire_atomic32 <module>fire_pkgL[n]` of the generated file); every later call reads the word. `FIRE_PKG_ENTER(FIRE_PKG_NAMED(word, "key"))`. */
#define FIRE_PKG_LOCKS 256
extern FIRE_RT_DATA fire_mutex g_pkgLocks[FIRE_PKG_LOCKS];
FIRE_RT_FN uint32_t fire_pkgLockIndex(const char* key);
FIRE_FN fire_mutex* pkgLockNamed(fire_atomic32* word, const char* key) {
    uint32_t i = fire_atomic_loadAcquire(word);
    if (FIRE_UNLIKELY(i == 0)) { i = fire_pkgLockIndex(key); fire_atomic_storeRelease(word, i); }
    return &g_pkgLocks[i - 1];
}
#define FIRE_PKG_NAMED(word, key) (*pkgLockNamed(&(word), (key)))
#endif
#ifdef FIRE_TASKS
FIRE_FN void taskYield(void);
FIRE_FN bool taskRunning(void);
FIRE_FN void workerBlockEnter(void);
FIRE_FN void workerBlockLeave(void);
extern FIRE_RT_DATA fire_atomic32 g_schedReady;
FIRE_FN bool schedSleeperDue(void);
FIRE_FN bool fire_homeWanted(void);
FIRE_FN bool fire_taskSliced(void);
#endif
/* (what a strand lets go of while it waits, and takes again - without the counting of a native that waits, see gilRelease) */
FIRE_FN void strandAcquire(void) {
    if (!g_isThread && g_mainOut) return;   /* (the main program serves sections out of the globals: it stays out until drainQueue ends) */
    if (!g_isThread) domMainEnter();
    else if (g_natDom && g_domReader == 1) domReadTake(NULL);   /* (the native that waited reads the domain: the read side first, then its package's lock) */
    if (g_pkgHeld) fire_mutex_lock(g_pkgHeld);
    FIRE_LENT_SAFE();
}
FIRE_FN void strandRelease(void) {
    if (!g_isThread && g_mainOut) return;
    FIRE_LENT_QUIET();
    if (g_pkgHeld) fire_mutex_unlock(g_pkgHeld);
    if (!g_isThread) domMainLeave(); else domReadLeave();
}
/* gilRelease ... gilAcquire around a wait in a native (and the runtime's own waits that do not go through blockUntil): on a task the worker is blocked
 * meanwhile - the pool may start another one for the waiting tasks. */
FIRE_FN bool fire_onHome(void);
FIRE_FN bool fire_inGroup(void);
FIRE_FN void taskSwitchOut(int action);
FIRE_FN void gilAcquire(void) {
#ifdef FIRE_TASKS
    if (g_isThread && taskRunning()) workerBlockLeave();
    else if (g_homeOff) { g_homeOff = 0; taskSwitchOut(1 /* TA_REQUEUE */); }   /* (back to the pool from the thread it waited on) */
#endif
    strandAcquire();
}
FIRE_FN void gilRelease(void) {
    strandRelease();
#ifdef FIRE_TASKS
    if (g_isThread && taskRunning()) {
        /* a task on the main program's thread does not wait there: it goes to a thread of its own for the wait (the main program goes on) */
        if (fire_onHome() && !fire_inGroup()) { g_homeOff = 1; taskSwitchOut(4 /* TA_DEDICATE */); }
        else workerBlockEnter();
    }
#endif
}
FIRE_FN void gilYield(void) {
    FIRE_PLAT_YIELD();
    FIRE_LENT_SAFE();
    if (!g_isThread) {
        if (fire_atomic_load(&g_dom.readersWaiting)) {
            if (g_pkgHeld) fire_mutex_unlock(g_pkgHeld);
            domMainYield();
            if (g_pkgHeld) fire_mutex_lock(g_pkgHeld);
        }
    } else if (g_pkgHeld) {
        /* (inside a native's callback: the others get the package and the main program its turn, then this thread takes again what it had, in the
         * order - the read side only for a native that reads the domain) */
        fire_mutex_unlock(g_pkgHeld);
        domReadLeave();
#ifdef FIRE_TASKS
        if ((fire_atomic_load(&g_schedReady) || schedSleeperDue() || fire_homeWanted()) && fire_taskSliced()) taskYield();
#endif
        if (g_natDom) domReadTake(NULL);
        fire_mutex_lock(g_pkgHeld);
    } else {
        domReadLeave();
#ifdef FIRE_TASKS
        /* (the end of a time slice: when other tasks wait for a worker - or the main program, whose thread this task borrows, may go on - this one goes
         * to the end of the queue) */
        if ((fire_atomic_load(&g_schedReady) || schedSleeperDue() || fire_homeWanted()) && fire_taskSliced()) taskYield();
#endif
    }
}
#else
FIRE_FN void gilAcquire(void) {
    uint64_t ticket;
    fire_mutex_lock(&g_gil.m);
    ticket = g_gil.next++;
    if (g_gil.serving != ticket) {
        fire_atomic_add(&g_gilWaiting, 1);
        while (g_gil.serving != ticket) fire_cond_wait(&g_gil.cv[ticket % FIRE_GIL_SLOTS], &g_gil.m);
        fire_atomic_add(&g_gilWaiting, (uint32_t)-1);
    }
    fire_mutex_unlock(&g_gil.m);
}
FIRE_FN void gilRelease(void) {
    fire_mutex_lock(&g_gil.m);
    g_gil.serving++;
    fire_cond_notifyAll(&g_gil.cv[g_gil.serving % FIRE_GIL_SLOTS]);
    fire_mutex_unlock(&g_gil.m);
}
#define FIRE_PKG_ENTER(m)
#define FIRE_PKG_LEAVE(m)
#define fire_natArg(v) false
#ifdef FIRE_PLAT_PARALLEL
/* A native of a package runs with the GIL in the hand (the GIL on real threads: a debug build, FIRE_GIL). After one that took long the threads that
 * wait for the GIL get their turn at once - a thread whose loop calls long natives kept it for the 4096 rounds of its tick otherwise, the main program
 * stood for seconds. (During the native they wait: only a native that lets go of the GIL itself - gilRelease - runs beside them.) */
#define FIRE_NAT_CLOCK() ((int)(fire_plat_nowMs() & 0x3FFFFFFF))
#define fire_natBegin(freeOfDomain) FIRE_NAT_CLOCK()
#define fire_natEnd(state) do { if (FIRE_UNLIKELY(fire_atomic_load(&g_gilWaiting)) && ((FIRE_NAT_CLOCK() - (state)) & 0x3FFFFFFF) >= 2) { gilRelease(); gilAcquire(); } } while (0)
#else
#define fire_natBegin(freeOfDomain) 0
#define fire_natEnd(state) ((void)(state))
#endif
/* Lets a thread that waits for the lock run (the ticket lock is fair: this thread queues up again behind it). */
FIRE_FN void gilYield(void) {
    FIRE_PLAT_YIELD();   /* (a scheduler of fire itself: the others get their turn - a thread that has not started yet waits for nothing) */
    if (fire_atomic_load(&g_gilWaiting)) { gilRelease(); gilAcquire(); }
}
#endif

/* An event: something changed that a waiting thread may be looking for (called with the GIL held, after the change). */
extern FIRE_RT_DATA fire_mutex g_evM;
extern FIRE_RT_DATA fire_cond g_evCv;
extern FIRE_RT_DATA uint64_t g_evCount;
#ifdef FIRE_TASKS
/* ---- The scheduler of tasks (docs/ROADMAP_TASKS.md step 3) ----------------------------------------------------------------------------------------
 * A task is a coroutine (fire_coro.h) with the state of a strand (ThreadLocals). Workers - system threads, one per core to begin with - take the ready
 * tasks from a queue and run each until it gives its turn away: at the end of a time slice (gilYield at the safe points: to the end of the queue), when it
 * waits (blockUntil: parked until an event or its time - Sleep is a time in the heap of the sleepers) or when it ends. A worker runs a task by switching to
 * it; the task switches back to the worker, which then does what the task asked for (requeue, park, free) - so a task is never in a queue while its stack is
 * still in use. A task that is woken while it is parking is put back by the worker that parks it (TS_WOKEN). The sleepers whose time has come go to the
 * front at every switch. A worker that waits inside a native (gilRelease) is counted as blocked; while tasks wait for a worker, another one is started
 * (the pool grows), and a worker that has had nothing to do for a while ends (never the last one). */
enum { TS_RUNNING, TS_PARKING, TS_PARKED, TS_WOKEN, TS_READY };
enum { TA_NONE, TA_REQUEUE, TA_PARK, TA_DONE, TA_DEDICATE };
typedef struct FireTask {
    fire_coro* coro;
    ThreadLocals* state;        /* its strand (fire_curTask while it runs) */
    void (*fn)(void*);
    void* arg;
    struct FireTask* next;      /* in the ready queue */
    struct FireTask* evNext;    /* in the list of those that wait for an event (or for one key: evList) */
    struct FireTask* evPrev;
    struct FireTask** evList;   /* ... the head of that list */
    const void* waitKey;        /* what it waits for (null: any event) */
    int64_t wakeAt;             /* in the heap of the sleepers: when */
    int32_t heapAt;             /* ... its place (-1: not in it) */
    fire_atomic32 st;           /* TS_... */
    bool evWaiting;
    uint8_t group;              /* a member of the main program's group (step 5c, an event handler): only on its thread, switched only where it waits */
} FireTask;
typedef struct FireSched {
    fire_mutex m;
    fire_cond cv;               /* idle workers wait here */
    FireTask* head;
    FireTask* tail;
    FireTask** heap;            /* the sleepers, a min-heap by wakeAt */
    uint32_t heapN, heapCap;
    int32_t workers, idle, cores;
    fire_atomic32 blocked;      /* workers inside a native that waits */
    fire_coro** spare;          /* coroutines of ended tasks with the default stack, for the next ones (a new stack costs a mapping, its end an unmapping) */
    uint32_t spareN, spareCap;
    struct FireWorker** ws;     /* the workers (an idle one steals from the others' queues) */
    uint32_t nws, wsCap;
    FireTask* groupHead;        /* the members of the main program's group that are ready (only its thread takes them) */
    FireTask* groupTail;
    fire_atomic32 idleA, workersA;   /* (idle and workers, readable without the lock) */
} FireSched;
#ifndef FIRE_TASK_STACK_BYTES
#define FIRE_TASK_STACK_BYTES (8u * 1024u * 1024u)   /* reserved per task like the stack of a system thread; only what is used is committed */
#endif
#ifndef FIRE_TASK_SPARE
#define FIRE_TASK_SPARE 64u
#endif
extern FIRE_RT_DATA FireSched g_sched;
extern FIRE_RT_DATA fire_atomic32 g_schedReady;    /* tasks in the ready queue (read without the lock: is anyone waiting?) */
extern FIRE_RT_DATA FireTask* g_evWaiters;         /* the tasks that wait for any event (under g_evM) */
/* The tasks that wait for one thing (a section granted or done, a message for an actor: the key is that object; Sleep: &g_terminate), in buckets by the key
 * (under g_evM): notifyKey wakes only them - with thousands of tasks waiting for their sections, waking all at every grant would be quadratic. */
#define FIRE_EV_BUCKETS 64u
extern FIRE_RT_DATA FireTask* g_evKeyed[FIRE_EV_BUCKETS];
#define FIRE_EV_BUCKET(key) (((uintptr_t)(key) >> 4) & (FIRE_EV_BUCKETS - 1u))
extern FIRE_RT_DATA fire_atomic32 g_schedOn;
extern FIRE_RT_DATA int64_t g_schedNextWake;     /* the time of the earliest sleeper (INT64_MAX: none) - read without the lock */
#if defined(__GNUC__) || defined(__clang__)
#define schedNextWakeGet() __atomic_load_n(&g_schedNextWake, __ATOMIC_RELAXED)
#define schedNextWakeSet(v) __atomic_store_n(&g_schedNextWake, (v), __ATOMIC_RELAXED)
#else
#define schedNextWakeGet() (*(volatile int64_t*)&g_schedNextWake)
#define schedNextWakeSet(v) (*(volatile int64_t*)&g_schedNextWake = (v))
#endif
/* (at a time slice: a sleeper whose time has come waits for a worker - all are busy) */
FIRE_FN bool schedSleeperDue(void) { int64_t w = schedNextWakeGet(); return w != INT64_MAX && fire_plat_nowMs() >= w; }
/* The worker of this system thread (its own context, the task it runs, what the task asked for): read anew after every switch - a task may go on elsewhere. */
typedef struct FireWorker {
    fire_coro* self; FireTask* cur; int action; int64_t idleSince;
    fire_mutex qm;              /* its own queue (step 3d): what this worker readies itself - a yield, a task started or woken by its task - goes there */
    FireTask* qh;
    FireTask* qt;
    uint8_t dedicated;          /* a system thread of one task (`await dedicated`): the task waits like a thread there - it never parks or yields */
    uint8_t home;               /* the main program's own thread (step 5a): it runs tasks only while the main program waits */
    uint32_t polls;             /* (home: the safe points of the task it runs - fire_homePoll reads the clock at every 32nd) */
} FireWorker;
extern FIRE_RT_DATA FireWorker g_homeWorker;
extern FIRE_RT_DATA ThreadLocals* g_homeState;   /* the main program's strand */
extern FIRE_RT_DATA fire_atomic32 g_groupLive;   /* members of its group that have not ended */
extern FIRE_RT_DATA fire_atomic32 g_evTick;      /* counts the events, read without a lock (notifyEvent, notifyKey) */
extern FIRE_RT_DATA fire_atomic32 g_homeSeen;    /* ... what the main program had seen when it lent its thread to a task */
#ifdef FIRE_TLS_EMULATED
#define g_worker (*(FireWorker**)&FIRE_TLS_SLOT(1))
#else
extern FIRE_TLS FireWorker* g_worker;
#endif
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static FireWorker* workerSelf(void) { return g_worker; }   /* (not inlined: the compiler must not keep the address of the thread-local across a switch) */
FIRE_FN bool taskRunning(void) { FireWorker* w = workerSelf(); return w && w->cur && !w->dedicated; }
/* (a task on the main program's thread: an event came since the main program lent it - perhaps what it waits for; the task yields at its next safe point) */
extern FIRE_RT_DATA int64_t g_homeUntil;   /* ... and the time it wants its thread back by (its deadline, at the latest a few ms on: blockUntil) */
#if defined(__GNUC__) || defined(__clang__)
#define homeUntilGet() __atomic_load_n(&g_homeUntil, __ATOMIC_RELAXED)
#define homeUntilSet(v) __atomic_store_n(&g_homeUntil, (v), __ATOMIC_RELAXED)
#else
#define homeUntilGet() (*(volatile int64_t*)&g_homeUntil)
#define homeUntilSet(v) (*(volatile int64_t*)&g_homeUntil = (v))
#endif
#ifndef FIRE_HOME_LEND_MS
#define FIRE_HOME_LEND_MS 10   /* the longest a task borrows the waiting main program's thread at a time (then it goes back to the pool's queue) */
#endif
/* (a task on the main program's thread: an event came since the main program lent it - perhaps what it waits for - or the main program's time has come;
 * the task yields at its next safe point) */
FIRE_FN bool fire_homeWanted(void) {
    FireWorker* w = workerSelf();
    int64_t until;
    if (!w || !w->home) return false;
    if (fire_atomic_load(&g_evTick) != fire_atomic_load(&g_homeSeen)) return true;
    until = homeUntilGet();
    return until != 0 && fire_plat_nowMs() >= until;
}
/* (the safe point of a task with FIRE_ATTN_HOME - every jump back of a loop, every entry of a function: the events at each, the clock at every 32nd) */
FIRE_FN bool fire_homePoll(void) {
    FireWorker* w = workerSelf();
    int64_t until;
    if (!w || !w->home || !w->cur || w->cur->group) return false;
    if (fire_atomic_load(&g_evTick) != fire_atomic_load(&g_homeSeen)) return true;
    if (++w->polls & 31u) return false;
    until = homeUntilGet();
    return until != 0 && fire_plat_nowMs() >= until;
}
/* (after a native, which may have taken long: the clock now) */
FIRE_FN void fire_homeNatEnd(void) { if (fire_homeWanted()) g_tick = 0; }
/* (the task that runs now - after its start or a switch, perhaps on another thread: the bit of its mask says whether it borrows the main program's thread) */
FIRE_FN void taskHomeMask(void) {
    FireWorker* w = workerSelf();
    if (w && w->home && w->cur && !w->cur->group) g_attnMask |= FIRE_ATTN_HOME;
    else g_attnMask &= ~FIRE_ATTN_HOME;
}
FIRE_FN bool fire_onHome(void) { FireWorker* w = workerSelf(); return w && w->home; }
/* (a task that ends its time slice at a safe point: not a member of the main program's group - it gives way only where it waits) */
FIRE_FN bool fire_taskSliced(void) { FireWorker* w = workerSelf(); return w && w->cur && !w->dedicated && !w->cur->group; }
FIRE_FN bool fire_inGroup(void) { FireWorker* w = workerSelf(); return w && w->cur && w->cur->group; }

#ifndef FIRE_TASK_SLEEP_IDLE_MS
#define FIRE_TASK_SLEEP_IDLE_MS 10000   /* a worker that had nothing to do for this long ends (not the last one) */
#endif

/* ---- the heap of the sleepers (under g_sched.m) */
FIRE_FN void schedHeapSwap(uint32_t a, uint32_t b) {
    FireTask* t = g_sched.heap[a];
    g_sched.heap[a] = g_sched.heap[b]; g_sched.heap[a]->heapAt = (int32_t)a;
    g_sched.heap[b] = t; t->heapAt = (int32_t)b;
}
FIRE_FN void schedHeapUp(uint32_t i) {
    while (i > 0 && g_sched.heap[(i - 1) / 2]->wakeAt > g_sched.heap[i]->wakeAt) { schedHeapSwap(i, (i - 1) / 2); i = (i - 1) / 2; }
}
FIRE_FN void schedHeapDown(uint32_t i) {
    for (;;) {
        uint32_t l = 2 * i + 1, r = l + 1, m = i;
        if (l < g_sched.heapN && g_sched.heap[l]->wakeAt < g_sched.heap[m]->wakeAt) m = l;
        if (r < g_sched.heapN && g_sched.heap[r]->wakeAt < g_sched.heap[m]->wakeAt) m = r;
        if (m == i) return;
        schedHeapSwap(i, m);
        i = m;
    }
}
FIRE_FN void schedHeapAdd(FireTask* t) {
    g_sched.heap = (FireTask**)fire_growPush(g_sched.heap, &g_sched.heapN, &g_sched.heapCap, sizeof(FireTask*));
    g_sched.heap[g_sched.heapN++] = t;
    t->heapAt = (int32_t)(g_sched.heapN - 1);
    schedHeapUp(g_sched.heapN - 1);
    schedNextWakeSet(g_sched.heap[0]->wakeAt);
}
FIRE_FN void schedHeapRemove(FireTask* t) {
    uint32_t i = (uint32_t)t->heapAt;
    if (t->heapAt < 0) return;
    t->heapAt = -1;
    if (i == g_sched.heapN - 1) g_sched.heapN--;
    else {
        g_sched.heap[i] = g_sched.heap[--g_sched.heapN];
        g_sched.heap[i]->heapAt = (int32_t)i;
        schedHeapDown(i);
        schedHeapUp(i);
    }
    schedNextWakeSet(g_sched.heapN ? g_sched.heap[0]->wakeAt : INT64_MAX);
}

FIRE_FN void workerStart(void);
/* (under g_sched.m) a task is ready: a worker that waits is woken, or one more is started while all are busy */
FIRE_FN void schedKickLocked(void) {
    if (g_sched.idle > 0) fire_cond_notifyAll(&g_sched.cv);
    else if (g_sched.workers - (int32_t)fire_atomic_load(&g_sched.blocked) < g_sched.cores) workerStart();
}
extern FIRE_RT_DATA fire_atomic32 g_evTick;
extern FIRE_RT_DATA fire_cond g_evCv;
/* (under g_sched.m) the task at the end of the shared ready queue - a member of the main program's group at the end of the group's: the main program's
 * thread takes it when it waits next (it is poked: the event count without the lock of the events, which is taken before this one elsewhere) */
FIRE_FN void schedPushLocked(FireTask* t) {
    t->next = NULL;
    if (t->group) {
        if (g_sched.groupTail) g_sched.groupTail->next = t; else g_sched.groupHead = t;
        g_sched.groupTail = t;
        fire_atomic_add(&g_evTick, 1);
        fire_cond_notifyAll(&g_evCv);
        fire_idleWake();
        return;
    }
    if (g_sched.tail) g_sched.tail->next = t; else g_sched.head = t;
    g_sched.tail = t;
    fire_atomic_add(&g_schedReady, 1);
    schedKickLocked();
}
/* The task at the end of a worker's own queue (no shared lock - only to wake or start another worker when one is idle or too few run). */
FIRE_FN void schedPushLocal(FireWorker* w, FireTask* t) {
    t->next = NULL;
    fire_mutex_lock(&w->qm);
    if (w->qt) w->qt->next = t; else w->qh = t;
    w->qt = t;
    fire_mutex_unlock(&w->qm);
    fire_atomic_add(&g_schedReady, 1);
    if (fire_atomic_load(&g_sched.idleA) || (int32_t)fire_atomic_load(&g_sched.workersA) - (int32_t)fire_atomic_load(&g_sched.blocked) < g_sched.cores) {
        fire_mutex_lock(&g_sched.m);
        schedKickLocked();
        fire_mutex_unlock(&g_sched.m);
    }
}
FIRE_FN FireTask* schedPopLocal(FireWorker* w) {
    FireTask* t;
    fire_mutex_lock(&w->qm);
    t = w->qh;
    if (t) { w->qh = t->next; if (!w->qh) w->qt = NULL; t->next = NULL; }
    fire_mutex_unlock(&w->qm);
    if (t) fire_atomic_add(&g_schedReady, (uint32_t)-1);
    return t;
}
/* Wakes a parked task (an event, its time, a section): ready again. A task that is still parking is put back by its worker (TS_WOKEN). */
FIRE_FN void taskWake(FireTask* t) {
    for (;;) {
        uint32_t st = fire_atomic_load(&t->st);
        if (st == TS_PARKED) {
            fire_mutex_lock(&g_sched.m);
            if (fire_atomic_load(&t->st) == TS_PARKED) {
                fire_atomic_store(&t->st, TS_READY);
                schedPushLocked(t);
                fire_mutex_unlock(&g_sched.m);
                return;
            }
            fire_mutex_unlock(&g_sched.m);
            continue;
        }
        if (st == TS_PARKING) {
            fire_mutex_lock(&g_sched.m);
            if (fire_atomic_load(&t->st) == TS_PARKING) { fire_atomic_store(&t->st, TS_WOKEN); fire_mutex_unlock(&g_sched.m); return; }
            fire_mutex_unlock(&g_sched.m);
            continue;
        }
        return;   /* (running, ready, woken already: nothing to do) */
    }
}
/* The running task gives its turn to the worker: `action` tells the worker what to do with it. Back here when the task runs again - perhaps elsewhere. */
FIRE_FN void taskSwitchOut(int action) {
    FireWorker* w = workerSelf();
    FireTask* t = w->cur;
    w->action = action;
    fire_coro_switch(t->coro, w->self);
    taskHomeMask();
}
/* (the end of a time slice) */
FIRE_FN void taskYield(void) { taskSwitchOut(TA_REQUEUE); }
/* Parks the running task until an event after `seen` - any (notifyEvent) when `key` is null, else one for the key (notifyKey) - or until `deadlineMs`
 * (0: none). */
FIRE_FN void taskWaitEvent(uint64_t seen, int64_t deadlineMs, const void* key) {
    FireTask* t = workerSelf()->cur;
    FireTask** list;
    fire_mutex_lock(&g_evM);
    if (g_evCount != seen) { fire_mutex_unlock(&g_evM); return; }
    fire_atomic_store(&t->st, TS_PARKING);
    list = key ? &g_evKeyed[FIRE_EV_BUCKET(key)] : &g_evWaiters;
    t->evPrev = NULL;
    t->evNext = *list;
    if (*list) (*list)->evPrev = t;
    *list = t;
    t->evList = list;
    t->waitKey = key;
    t->evWaiting = true;
    fire_mutex_unlock(&g_evM);
    if (deadlineMs) {
        fire_mutex_lock(&g_sched.m);
        t->wakeAt = deadlineMs;
        schedHeapAdd(t);
        if (g_sched.idle > 0) fire_cond_notifyAll(&g_sched.cv);   /* (an idle worker waits until the earliest sleeper) */
        fire_mutex_unlock(&g_sched.m);
    }
    taskSwitchOut(TA_PARK);
    /* (woken: out of the lists it may still be in) */
    fire_mutex_lock(&g_evM);
    if (t->evWaiting) {
        if (t->evPrev) t->evPrev->evNext = t->evNext; else *t->evList = t->evNext;
        if (t->evNext) t->evNext->evPrev = t->evPrev;
        t->evWaiting = false;
    }
    fire_mutex_unlock(&g_evM);
    if (deadlineMs) {
        fire_mutex_lock(&g_sched.m);
        schedHeapRemove(t);
        fire_mutex_unlock(&g_sched.m);
    }
}

/* ---- the workers */
FIRE_FN void workerBlockEnter(void) {
    fire_atomic_add(&g_sched.blocked, 1);
    if (fire_atomic_load(&g_schedReady)) {
        fire_mutex_lock(&g_sched.m);
        if (fire_atomic_load(&g_schedReady) && g_sched.idle == 0 && g_sched.workers - (int32_t)fire_atomic_load(&g_sched.blocked) < g_sched.cores) workerStart();
        fire_mutex_unlock(&g_sched.m);
    }
}
FIRE_FN void workerBlockLeave(void) { fire_atomic_add(&g_sched.blocked, (uint32_t)-1); }
FIRE_FN void dedicatedMain(void* arg);
/* The next task for a worker (under g_sched.m): the sleepers whose time has come first, then the queue; none: it waits (until the earliest sleeper), or -
 * idle for long and not the last one - it ends (NULL). */
/* (under g_sched.m) the sleepers whose time has come are ready */
FIRE_FN void schedWakeDueLocked(int64_t now) {
    while (g_sched.heapN && g_sched.heap[0]->wakeAt <= now) {
        FireTask* s = g_sched.heap[0];
        schedHeapRemove(s);
        if (fire_atomic_load(&s->st) == TS_PARKED) { fire_atomic_store(&s->st, TS_READY); schedPushLocked(s); }
        else if (fire_atomic_load(&s->st) == TS_PARKING) fire_atomic_store(&s->st, TS_WOKEN);
    }
}
FIRE_FN FireTask* schedTake(FireWorker* w) {
    for (;;) {
        int64_t now = fire_plat_nowMs(), wait = -1;
        schedWakeDueLocked(now);
        if (g_sched.head) {
            FireTask* t = g_sched.head;
            g_sched.head = t->next;
            if (!g_sched.head) g_sched.tail = NULL;
            fire_atomic_add(&g_schedReady, (uint32_t)-1);
            w->idleSince = 0;
            return t;
        }
        {
            /* (nothing shared: steal the oldest task of another worker's queue) */
            uint32_t i;
            for (i = 0; i < g_sched.nws; i++) {
                FireTask* t;
                if (g_sched.ws[i] == w) continue;
                t = schedPopLocal(g_sched.ws[i]);
                if (t) { w->idleSince = 0; return t; }
            }
        }
        if (!w->idleSince) w->idleSince = now;
        if (now - w->idleSince >= FIRE_TASK_SLEEP_IDLE_MS && g_sched.workers > 1) return NULL;
        if (g_sched.heapN) wait = g_sched.heap[0]->wakeAt - now;
        if (wait < 0 || wait > 1000) wait = 1000;
        g_sched.idle++;
        fire_atomic_add(&g_sched.idleA, 1);
        fire_cond_waitFor(&g_sched.cv, &g_sched.m, wait < 1 ? 1 : wait);
        g_sched.idle--;
        fire_atomic_add(&g_sched.idleA, (uint32_t)-1);
    }
}
FIRE_FN void workerMain(void* arg) {
    FireWorker w;
    (void)arg;
    memset(&w, 0, sizeof w);
    w.self = fire_coro_self();
    fire_mutex_init(&w.qm);
    g_worker = &w;
    fire_mutex_lock(&g_sched.m);
    g_sched.ws = (FireWorker**)fire_growPush(g_sched.ws, &g_sched.nws, &g_sched.wsCap, sizeof(FireWorker*));
    g_sched.ws[g_sched.nws++] = &w;
    for (;;) {
        FireTask* t;
        fire_mutex_unlock(&g_sched.m);
        t = schedPopLocal(&w);   /* (its own queue first, without the shared lock) */
        fire_mutex_lock(&g_sched.m);
        if (!t) t = schedTake(&w);
        if (!t) break;
        fire_mutex_unlock(&g_sched.m);
        w.cur = t;
        w.action = TA_NONE;
        fire_atomic_store(&t->st, TS_RUNNING);
        fire_curTask = t->state;
        fire_coro_switch(w.self, t->coro);
        fire_curTask = NULL;
        w.cur = NULL;
        if (w.action == TA_REQUEUE) {
            fire_atomic_store(&t->st, TS_READY);
            schedPushLocal(&w, t);   /* (to the end of its own queue: the others there run first) */
            fire_mutex_lock(&g_sched.m);
            continue;
        }
        fire_mutex_lock(&g_sched.m);
        if (w.action == TA_PARK) {
            if (fire_atomic_load(&t->st) == TS_WOKEN) { fire_atomic_store(&t->st, TS_READY); schedPushLocked(t); }
            else fire_atomic_store(&t->st, TS_PARKED);
        } else if (w.action == TA_DEDICATE) {
            fire_mutex_unlock(&g_sched.m);
            fire_thread_detach(fire_thread_start(dedicatedMain, t, 256 * 1024));   /* (it switches to the task's own stack at once) */
            fire_mutex_lock(&g_sched.m);
        } else if (w.action == TA_DONE) {
            if (t->coro->stackSize + 4096u >= FIRE_TASK_STACK_BYTES && t->coro->stackSize <= FIRE_TASK_STACK_BYTES && g_sched.spareN < FIRE_TASK_SPARE) {
                g_sched.spare = (fire_coro**)fire_growPush(g_sched.spare, &g_sched.spareN, &g_sched.spareCap, sizeof(fire_coro*));
                g_sched.spare[g_sched.spareN++] = t->coro;
                free(t);
            } else {
                fire_mutex_unlock(&g_sched.m);
                fire_coro_free(t->coro);
                free(t);
                fire_mutex_lock(&g_sched.m);
            }
        }
    }
    {
        /* (out of the list: its queue is empty, it was idle) */
        uint32_t i;
        for (i = 0; i < g_sched.nws; i++) if (g_sched.ws[i] == &w) { g_sched.ws[i] = g_sched.ws[--g_sched.nws]; break; }
    }
    g_sched.workers--;
    fire_atomic_add(&g_sched.workersA, (uint32_t)-1);
    fire_mutex_unlock(&g_sched.m);
    g_worker = NULL;
}
/* (under g_sched.m) one more worker */
FIRE_FN void workerStart(void) {
    g_sched.workers++;
    fire_atomic_add(&g_sched.workersA, 1);
    fire_thread_detach(fire_thread_start(workerMain, NULL, 256 * 1024));
}
/* `await dedicated`: the system thread of one task until it goes back to the pool (TA_REQUEUE) or ends (TA_DONE). There it is no task of the pool
 * (taskRunning is false): it waits, sleeps and blocks in natives like a thread, without holding a worker. */
FIRE_FN void dedicatedMain(void* arg) {
    FireTask* t = (FireTask*)arg;
    FireWorker w;
    memset(&w, 0, sizeof w);
    w.self = fire_coro_self();
    w.dedicated = 1;
    w.cur = t;
    w.action = TA_NONE;
    g_worker = &w;
    fire_atomic_store(&t->st, TS_RUNNING);
    fire_curTask = t->state;
    fire_coro_switch(w.self, t->coro);
    fire_curTask = NULL;
    g_worker = NULL;
    if (w.action == TA_REQUEUE) {
        fire_mutex_lock(&g_sched.m);
        fire_atomic_store(&t->st, TS_READY);
        schedPushLocked(t);
        fire_mutex_unlock(&g_sched.m);
    } else {   /* (TA_DONE: a dedicated task never parks) */
        fire_coro_free(t->coro);
        free(t);
    }
    fire_coro_selfRelease();
}
/* Step 5a - the main program is pinned to its own system thread, but not alone on it: while it waits (blockUntil: Sleep, `process`, `await`, a section)
 * that thread runs the tasks that wait for a worker - one at a time, then the main program looks at what it waits for again. The main program itself is
 * no coroutine (its stack is the thread's), so it never moves; a task that runs here yields at its next safe point once an event came (fire_homeWanted).
 * Returns false when there was nothing to run. */
FIRE_FN void homeRun(FireTask* t);
FIRE_FN void homeInit(void) {
    FireWorker* w = &g_homeWorker;
    if (w->self) return;
    {
        w->self = fire_coro_self();
        w->home = 1;
        fire_mutex_init(&w->qm);
        fire_mutex_lock(&g_sched.m);
        g_sched.ws = (FireWorker**)fire_growPush(g_sched.ws, &g_sched.nws, &g_sched.wsCap, sizeof(FireWorker*));
        g_sched.ws[g_sched.nws++] = w;   /* (the tasks its tasks start go to its queue: the others may steal them) */
        fire_mutex_unlock(&g_sched.m);
    }
}
/* (under g_sched.m) the next ready member of the main program's group */
FIRE_FN FireTask* groupPopLocked(void) {
    FireTask* t = g_sched.groupHead;
    if (t) { g_sched.groupHead = t->next; if (!g_sched.groupHead) g_sched.groupTail = NULL; t->next = NULL; }
    return t;
}
FIRE_FN bool homeHelp(void) {
    FireWorker* w = &g_homeWorker;
    FireTask* t;
    bool spare;
    if (!fire_atomic_load(&g_schedOn)) return false;
    homeInit();
    fire_mutex_lock(&g_sched.m);
    /* (the sleepers whose time has come first: a member of the group that sleeps is woken only here or at the UI loop's switch point - fire_groupRun -
     * not by a worker of the pool, of which there may be none; the end of the program waits for it here) */
    schedWakeDueLocked(fire_plat_nowMs());
    t = groupPopLocked();   /* (the group first: its members run nowhere else) */
    /* (another task only when it waits for a worker: none is idle and the pool cannot grow - else a worker of the pool takes it, and the main program
     * keeps its thread: a task that computes there would hold it until its next safe point) */
    spare = g_sched.idle > 0 || g_sched.workers - (int32_t)fire_atomic_load(&g_sched.blocked) < g_sched.cores;
    fire_mutex_unlock(&g_sched.m);
    if (!t && spare) return false;
    if (!t) t = schedPopLocal(w);
    if (!t) {
        uint32_t i;
        fire_mutex_lock(&g_sched.m);
        schedWakeDueLocked(fire_plat_nowMs());
        t = groupPopLocked();
        if (!t && g_sched.head) {
            t = g_sched.head;
            g_sched.head = t->next;
            if (!g_sched.head) g_sched.tail = NULL;
            fire_atomic_add(&g_schedReady, (uint32_t)-1);
        }
        for (i = 0; !t && i < g_sched.nws; i++) if (g_sched.ws[i] != w) t = schedPopLocal(g_sched.ws[i]);   /* (under the lock: the list may grow) */
        fire_mutex_unlock(&g_sched.m);
    }
    if (!t) return false;
    homeRun(t);
    return true;
}
/* Runs a task on the main program's thread until it switches out, then does what it asked for (the main program is not a task: it lends its thread). */
FIRE_FN void homeRun(FireTask* t) {
    FireWorker* w = &g_homeWorker;
    ThreadLocals* mine = fire_curTask;
    g_worker = w;
    w->cur = t;
    w->action = TA_NONE;
    w->polls = 0;
    fire_atomic_store(&t->st, TS_RUNNING);
    fire_curTask = t->state;
    if (!t->group) fire_atomic_or(&g_attn, FIRE_ATTN_HOME);   /* (the task looks at its safe points whether the main program wants its thread back) */
    fire_coro_switch(w->self, t->coro);
    fire_atomic_and(&g_attn, ~(uint32_t)FIRE_ATTN_HOME);
    fire_curTask = mine;
    w->cur = NULL;
    g_worker = NULL;   /* (the main program is no task) */
    if (w->action == TA_DEDICATE) { fire_thread_detach(fire_thread_start(dedicatedMain, t, 256 * 1024)); return; }
    fire_mutex_lock(&g_sched.m);
    if (w->action == TA_REQUEUE) { fire_atomic_store(&t->st, TS_READY); schedPushLocked(t); }   /* (to the shared queue: the main program may keep its thread now) */
    else if (w->action == TA_PARK) {
        if (fire_atomic_load(&t->st) == TS_WOKEN) { fire_atomic_store(&t->st, TS_READY); schedPushLocked(t); }
        else fire_atomic_store(&t->st, TS_PARKED);
    } else if (w->action == TA_DONE) {
        if (t->coro->stackSize + 4096u >= FIRE_TASK_STACK_BYTES && t->coro->stackSize <= FIRE_TASK_STACK_BYTES && g_sched.spareN < FIRE_TASK_SPARE) {
            g_sched.spare = (fire_coro**)fire_growPush(g_sched.spare, &g_sched.spareN, &g_sched.spareCap, sizeof(fire_coro*));
            g_sched.spare[g_sched.spareN++] = t->coro;
            free(t);
        } else {
            fire_mutex_unlock(&g_sched.m);
            fire_coro_free(t->coro);
            free(t);
            return;
        }
    }
    fire_mutex_unlock(&g_sched.m);
}
/* Where a task begins: its strand, its function, then the worker frees it. */
FIRE_FN void taskEntry(void* p) {
    FireTask* t = (FireTask*)p;
    fire_strandAttach();
    t->state = fire_curTask;
    fire_stackGuardSet(t->coro && t->coro->base ? t->coro->stackLow : NULL, t->coro && t->coro->base ? t->coro->stackSize : 0);   /* (the coroutine's stack) */
    taskHomeMask();
    t->fn(t->arg);
    t->state = NULL;   /* (the strand was let go of at the end of the function) */
    taskSwitchOut(TA_DONE);
}
/* Starts a task that runs fn(arg) (stackBytes 0: the default). */
FIRE_FN void taskSpawn(void (*fn)(void*), void* arg, uint32_t stackBytes) {
    FireTask* t = (FireTask*)fire_calloc(1, sizeof(FireTask));
    if (!t) allocFailed();
    t->fn = fn;
    t->arg = arg;
    t->heapAt = -1;
    fire_mutex_lock(&g_sched.m);
    if (!stackBytes && g_sched.spareN) { t->coro = g_sched.spare[--g_sched.spareN]; fire_coro_reset(t->coro, taskEntry, t); }
    fire_mutex_unlock(&g_sched.m);
    if (!t->coro) t->coro = fire_coro_new(taskEntry, t, stackBytes ? stackBytes : FIRE_TASK_STACK_BYTES);
    if (!t->coro) allocFailed();
    if (taskRunning()) {
        /* (started by a task: into its worker's own queue) */
        fire_atomic_store(&t->st, TS_READY);
        schedPushLocal(workerSelf(), t);
        return;
    }
    fire_mutex_lock(&g_sched.m);
    if (!fire_atomic_exchange(&g_schedOn, 1)) g_sched.cores = fire_plat_cores();
    fire_atomic_store(&t->st, TS_READY);
    schedPushLocked(t);
    fire_mutex_unlock(&g_sched.m);
}
#endif
#ifdef FIRE_TASKS
/* (under g_evM) wakes the tasks of a list - all, or those that wait for `key` */
FIRE_FN void evWakeList(FireTask** list, const void* key) {
    FireTask* t = *list;
    while (t) {
        FireTask* n = t->evNext;
        if (!key || t->waitKey == key) {
            if (t->evPrev) t->evPrev->evNext = t->evNext; else *list = t->evNext;
            if (t->evNext) t->evNext->evPrev = t->evPrev;
            t->evWaiting = false;
            t->evNext = t->evPrev = NULL;
            taskWake(t);
        }
        t = n;
    }
}
#endif
/* Something changed that a waiting strand may be looking for: the system threads look again, and the tasks that wait for any event. */
FIRE_FN void notifyEvent(void) {
    fire_mutex_lock(&g_evM);
    g_evCount++;
#ifdef FIRE_TASKS
    fire_atomic_add(&g_evTick, 1);
#endif
    fire_cond_notifyAll(&g_evCv);
#ifdef FIRE_TASKS
    evWakeList(&g_evWaiters, NULL);
#endif
    fire_mutex_unlock(&g_evM);
    fire_idleWake();
}
/* ... for one thing (`key`: a section request, an actor): the system threads, and only the tasks that wait for it. */
FIRE_FN void notifyKey(const void* key) {
    fire_mutex_lock(&g_evM);
    g_evCount++;
#ifdef FIRE_TASKS
    fire_atomic_add(&g_evTick, 1);
#endif
    fire_cond_notifyAll(&g_evCv);
#ifdef FIRE_TASKS
    evWakeList(&g_evKeyed[FIRE_EV_BUCKET(key)], key);
#else
    (void)key;
#endif
    fire_mutex_unlock(&g_evM);
    fire_idleWake();
}
/* ... for everyone (terminate). */
FIRE_FN void notifyEventAll(void) {
    fire_mutex_lock(&g_evM);
    g_evCount++;
#ifdef FIRE_TASKS
    fire_atomic_add(&g_evTick, 1);
#endif
    fire_cond_notifyAll(&g_evCv);
#ifdef FIRE_TASKS
    {
        uint32_t b;
        evWakeList(&g_evWaiters, NULL);
        for (b = 0; b < FIRE_EV_BUCKETS; b++) evWakeList(&g_evKeyed[b], NULL);
    }
#endif
    fire_mutex_unlock(&g_evM);
    fire_idleWake();
}

/* Signals. Bit 0 is for every thread (terminate), bit 1 for the main program only (thread exceptions), bit 2 for the main program too (sections and jobs that
 * wait for it; looked at only at a loop's jump back, and only in the mode `safepoints` - see g_globalJobs). */
enum { ATTN_ALL = 1, ATTN_MAIN = 2, ATTN_SECT = 4, ATTN_PEER = 8,   /* (ATTN_PEER: a fire thread is asked for a section of its own, see ThreadRec) */
       ATTN_DOM = 16, ATTN_HOME = 32 };   /* (ATTN_HOME: FIRE_ATTN_HOME) */   /* (the fire threads that hold the read side of the globals' lock are asked to let go at their next safe point, see domReadersAsk) */
extern FIRE_RT_DATA fire_atomic32 g_attn;
#ifdef FIRE_NO_GIL
/* The main program in a native of a package whose arguments are not of the shared domain (docs/spec/THREADING_DESIGN.md section 7): it does not touch the
 * globals meanwhile, so the threads need not wait for it - one that waits to read takes its place (domLendMain), one that asks for a section gets it
 * (fire_sectionGrantedAway) and a call on an object of the globals runs in such a section. Going away costs a store; only when a thread took the place
 * does the main program wait at its return, as after a wait. A callback of the native into fire code (callLam) comes back first (fire_awayPause). */
extern FIRE_RT_DATA int32_t g_awayDepth;   /* (the main program's: how deep it is in natives that let it go away) */
FIRE_FN void fire_awayBegin(void) {
    if (g_isThread || g_awayDepth++ != 0) return;
    fire_atomic_storeRelease(&g_dom.away, 1);
    /* (who waits already: the readers at the lock, the sections in the queue) */
    if (fire_atomic_load(&g_dom.readersWaiting) || (fire_atomic_load(&g_attn) & ATTN_SECT)) {
        fire_mutex_lock(&g_dom.m);
        fire_cond_notifyAll(&g_dom.cv);
        fire_mutex_unlock(&g_dom.m);
        notifyEventAll();
    }
}
FIRE_FN void fire_awayEnd(void) {
    if (g_isThread || --g_awayDepth != 0) return;
    if (fire_atomic_exchange(&g_dom.away, 0) == 2) {
        /* (a thread took the place: wait for it like after a wait - the package's lock goes back meanwhile, the order is the globals first) */
        if (g_pkgHeld) fire_mutex_unlock(g_pkgHeld);
        domMainEnter();
        if (g_pkgHeld) fire_mutex_lock(g_pkgHeld);
    }
}
/* (a callback of the native: the main program is back for it, and away again after it) */
FIRE_FN int32_t fire_awayPause(void) {
    int32_t depth = g_awayDepth;
    if (depth == 0 || g_isThread) return 0;
    g_awayDepth = 1;
    fire_awayEnd();
    return depth;
}
FIRE_FN void fire_awayResume(int32_t depth) {
    if (depth == 0) return;
    fire_awayBegin();
    g_awayDepth = depth;
}
/* (may the main program go away for a native with this argument: not one of the shared domain - the native would read it while a thread changes it) */
FIRE_FN bool fire_awayArg(Value v) {
    if (v.kind == K_Class) return !(FIRE_FLAGS_READ(&asObj(v)->h) & 64);   /* (64: F_SHARED, the shared domain) */
    if (v.kind == K_Array || v.kind == K_Buffer) { Owned* o = ownedOf(v); return o != NULL && !(FIRE_FLAGS_READ(o) & 64); }
    return true;
}
/* (is the main program away now: a call of a thread on an object of the globals runs in a section of its own instead of as a job) */
FIRE_FN bool fire_mainAway(void) { return fire_atomic_load(&g_dom.away) != 0; }
#else
#define fire_mainAway() false
#define fire_awayBegin() ((void)0)
#define fire_awayEnd() ((void)0)
#define fire_awayPause() 0
#define fire_awayResume(d) ((void)(d))
#define fire_awayArg(v) false
#endif

/* `requested` is read by every thread at its safe points (atomic); the claim (the first call wins) and `value` are under g_thrM. */
typedef struct TerminateState { fire_atomic32 requested; Value value; } TerminateState;
extern FIRE_RT_DATA TerminateState g_terminate;
#define terminateRequested() (fire_atomic_load(&g_terminate.requested) != 0)
/* The small tables of the threads (docs/ROADMAP_TASKS.md step 1d): g_thrM for the thread list, the live count, their exceptions and the
 * terminate value; g_reqM for the queue of sections and jobs; g_mailboxM for the mailboxes of the actors. Each is held only for the change itself (never
 * while fire code runs or a thread waits). */
extern FIRE_RT_DATA fire_mutex g_thrM, g_reqM, g_mailboxM, g_cancelM;
extern FIRE_RT_DATA OwnList g_terminateOwn;   /* what a terminate value owns lives on until the process ends */

FIRE_FN int64_t steadyMs(void) { return fire_plat_nowMs(); }

/* ---- Step 6 - cancellation (docs/ROADMAP_TASKS.md section 6) ----------------------------------------------------------------------------------------
 * A node is cancelled itself (Cancel), by its time limit, or by one of its parents: a task that awaits with `until` follows its caller's token and the
 * given ones. Nodes are counted (the handles of the program, the tasks and nodes that follow them) and live apart from the fire objects; a node knows its
 * parents only - a check walks up (a tree of a few levels). Cancel wakes every wait (notifyEventAll): each looks at its token again. */
typedef struct CancelNode {
    fire_atomic32 refs;
    fire_atomic32 state;           /* bit 0 cancelled, bit 1 the time limit ran out */
    int64_t deadline;              /* steadyMs, 0: none (set before the node is shared, or under g_cancelM) */
    uint32_t nparents;
    struct CancelNode* parents[4];
} CancelNode;
typedef struct TokFrame { CancelNode* node; Handler* handlers; struct TokFrame* prev; } TokFrame;
extern FIRE_RT_DATA fire_mutex g_cancelM;
FIRE_FN CancelNode* cancelNew(void) {
    CancelNode* n = (CancelNode*)fire_calloc(1, sizeof(CancelNode));
    if (!n) allocFailed();
    fire_atomic_store(&n->refs, 1);
    return n;
}
FIRE_FN void cancelRetain(CancelNode* n) { if (n) fire_atomic_add(&n->refs, 1); }
FIRE_FN void cancelRelease(CancelNode* n) {
    uint32_t i;
    if (!n || fire_atomic_addAcqRel(&n->refs, (uint32_t)-1) != 1) return;
    for (i = 0; i < n->nparents; i++) cancelRelease(n->parents[i]);
    free(n);
}
/* (a parent - its count is taken here) */
FIRE_FN void cancelLink(CancelNode* n, CancelNode* parent) {
    if (!parent || n->nparents >= 4) return;
    cancelRetain(parent);
    n->parents[n->nparents++] = parent;
}
FIRE_FN int64_t cancelDeadlineOf(CancelNode* n) { int64_t d; fire_mutex_lock(&g_cancelM); d = n->deadline; fire_mutex_unlock(&g_cancelM); return d; }
/* 0: not cancelled; 1 cancelled, 2 a time limit ran out - its own or of a parent */
FIRE_FN int cancelStateAt(CancelNode* n, int depth) {
    uint32_t s, i;
    int64_t d;
    if (!n) return 0;
    s = fire_atomic_loadAcquire(&n->state);
    if (s) return (s & 1) ? 1 : 2;   /* (bit 0 cancelled, bit 1 the time limit) */
    d = cancelDeadlineOf(n);
    if (d && steadyMs() >= d) { fire_atomic_or(&n->state, 2); return 2; }
    if (depth > 64) return 0;
    for (i = 0; i < n->nparents; i++) { int ps = cancelStateAt(n->parents[i], depth + 1); if (ps) return ps; }
    return 0;
}
FIRE_FN int cancelState(CancelNode* n) { return cancelStateAt(n, 0); }
/* The earliest time limit of the node and its parents (steadyMs), 0: none. */
FIRE_FN int64_t cancelDeadline(CancelNode* n) {
    int64_t d, pd;
    uint32_t i;
    if (!n) return 0;
    d = cancelDeadlineOf(n);
    for (i = 0; i < n->nparents; i++) { pd = cancelDeadline(n->parents[i]); if (pd && (!d || pd < d)) d = pd; }
    return d;
}
FIRE_FN void cancelAfterMs(CancelNode* n, int64_t ms) {
    int64_t at = steadyMs() + (ms > 0 ? ms : 0);
    fire_mutex_lock(&g_cancelM);
    if (!n->deadline || at < n->deadline) n->deadline = at;
    fire_mutex_unlock(&g_cancelM);
    notifyEventAll();   /* (a wait looks at its new time limit) */
}
FIRE_FN void cancelFire(CancelNode* n) { if (!n) return; fire_atomic_or(&n->state, 1); notifyEventAll(); }
/* The token of the running task (the innermost `until`, else its own). */
FIRE_FN CancelNode* fire_curToken(void) { return g_tokTop ? g_tokTop->node : g_token; }
/* The exception of a wait that ends because the task is cancelled (with the unwinding set). */
FIRE_FN void fire_throwCancelled(int state) {
    if (state == 2) fireError("TimeoutException", "The time limit ran out.");
    else fireError("CancelledException", "The task was cancelled.");
}
/* `await ... until x` (OpCode.CancelPush): a node that follows the given ones (handles of __Cancel.Limit, their counts go to it) and - for `await` - the
 * caller's token; `forFire`: the node of the next `fire` (a thread does not follow its caller). */
FIRE_FN void fire_untilPush(const Value* limits, uint32_t n, bool forFire) {
    CancelNode* node = cancelNew();
    uint32_t i;
    if (!forFire) cancelLink(node, fire_curToken());
    for (i = 0; i < n; i++) {
        CancelNode* p = limits[i].kind == K_Int ? (CancelNode*)(intptr_t)limits[i].i : NULL;
        cancelLink(node, p);
        cancelRelease(p);
    }
    if (forFire) { cancelRelease(g_fireToken); g_fireToken = node; return; }
    {
        TokFrame* f = (TokFrame*)fire_malloc(sizeof(TokFrame));
        if (!f) allocFailed();
        f->node = node;
        f->handlers = g_handlers;
        f->prev = g_tokTop;
        g_tokTop = f;
    }
}
FIRE_FN void fire_untilPop(void) {
    TokFrame* f = g_tokTop;
    if (!f) return;
    g_tokTop = f->prev;
    cancelRelease(f->node);
    free(f);
}
/* (throwValueR: a catch outside the frames - its handler was there before the frame began) */
FIRE_FN void fire_untilCaught(Handler* h) {
    while (g_tokTop) {
        Handler* x;
        bool outside = false;
        for (x = g_tokTop->handlers; x; x = x->prev) if (x == h) { outside = true; break; }
        if (!outside) return;
        fire_untilPop();
    }
}
/* The natives of the prelude's CancellationSource / CancellationToken: a node is an int handle (0: none). */
FIRE_FN Value fire_cancel_new(Value linked) {
    CancelNode* n = cancelNew();
    if (linked.kind == K_Bool && linked.i) cancelLink(n, fire_curToken());
    return Int((int64_t)(intptr_t)n);
}
FIRE_FN CancelNode* fire_cancelOf(Value h) { return h.kind == K_Int ? (CancelNode*)(intptr_t)h.i : NULL; }
FIRE_FN Value fire_cancel_release(Value h) { cancelRelease(fire_cancelOf(h)); return Undef(); }
FIRE_FN Value fire_cancel_state(Value h) { return Int(cancelState(fire_cancelOf(h))); }
FIRE_FN Value fire_cancel_current(void) { CancelNode* n = fire_curToken(); cancelRetain(n); return Int((int64_t)(intptr_t)n); }
FIRE_FN Value fire_cancel_ref(Value h) { CancelNode* n = fire_cancelOf(h); cancelRetain(n); return Int((int64_t)(intptr_t)n); }
FIRE_FN Value fire_cancel_cancel(Value h) { cancelFire(fire_cancelOf(h)); return Undef(); }
FIRE_FN bool timeTicksOf(Value v, int64_t* ticks);
FIRE_FN Value fire_cancel_after(Value h, Value t) {
    int64_t ticks;
    CancelNode* n = fire_cancelOf(h);
    if (!timeTicksOf(t, &ticks)) return fireError("ArgumentException", "CancelAfter expects a time value (5s, 200ms) or a TimeSpan.");
    if (n) cancelAfterMs(n, (ticks + TICKS_PER_MS - 1) / TICKS_PER_MS);
    return Undef();
}
FIRE_FN Value fire_cancel_time(Value t) {
    int64_t ticks;
    CancelNode* n;
    if (!timeTicksOf(t, &ticks)) return fireError("ArgumentException", "until expects a token, a source or a time value (5s, 200ms).");
    n = cancelNew();
    n->deadline = steadyMs() + (ticks + TICKS_PER_MS - 1) / TICKS_PER_MS;
    return Int((int64_t)(intptr_t)n);
}
/* (a wait that also ends when the token is cancelled) */
typedef struct TokWait { bool (*pred)(void*); void* ctx; CancelNode* token; } TokWait;
FIRE_FN bool fire_tokWaitPred(void* c) { TokWait* w = (TokWait*)c; return (w->pred && w->pred(w->ctx)) || cancelState(w->token) != 0; }

/* Waits - with the GIL released - until `pred(ctx)` (evaluated with the GIL held) is true. Returns false when it was cut short by `terminate`
 * (`stopOnTerminate`) or when the deadline passed (`deadlineMs` on the steady clock, 0 = none). */
#ifdef FIRE_NO_GIL
FIRE_FN void threadServe(void);
FIRE_FN void threadServeCalls(void);
FIRE_FN void threadRecBegin(void);
FIRE_FN void threadRecEnd(void);
#endif
FIRE_FN bool fire_sleepWake(void* ctx);
FIRE_FN bool fire_sectionGranted(void* ctx);
FIRE_FN bool fire_sectionDone(void* ctx);
FIRE_FN bool fire_actorReady(void* ctx);
FIRE_FN bool fire_replyDone(void* ctx);
FIRE_FN bool fire_tokWaitPred(void* ctx);
FIRE_FN bool fire_complDone(void* ctx);   /* (a Completion: notifyKey of its node) */
FIRE_FN bool fire_fdReady(void* ctx);     /* (__fd_wait: notifyKey of the waiter) */
FIRE_FN bool fire_fdOrChanReady(void* ctx);   /* (__fd_wait with a channel: the same key - the waiter is its first member) */
FIRE_FN bool fire_sectionGrantedAway(void* ctx);   /* (a section: notifyKey of its request, or notifyEventAll when the main program goes away) */
#ifdef FIRE_TASKS
FIRE_FN bool fire_awaitDone(void* ctx);
#endif
FIRE_FN bool blockUntil(bool (*pred)(void*), void* ctx, bool stopOnTerminate, int64_t deadlineMs) {
    for (;;) {
        int64_t now, slice = 5;
        uint64_t seen;
#ifdef FIRE_NO_GIL
        threadServe();   /* (a fire thread that waits grants the sections other threads ask of it) */
        threadServeCalls();   /* (... and runs the calls of its lambdas: two threads that call each other's do not block each other) */
#endif
        /* (the count of the events before the condition is looked at: an event between the two - the condition true by then - makes the wait below end at
         * once; read after it, the event would be lost and the wait would last until the next one) */
        fire_mutex_lock(&g_evM);
        seen = g_evCount;
        fire_mutex_unlock(&g_evM);
        if (pred(ctx)) return true;
        if (stopOnTerminate && terminateRequested()) return false;
        now = steadyMs();
        if (deadlineMs && now >= deadlineMs) return false;
        /* (the main program waits: the windows of its thread read what the system has for them) */
        if (fire_atomic_load(&g_idleOn) && fire_isMainProgram()) g_idlePump();
#ifdef FIRE_NO_GIL
        strandRelease();
#else
        gilRelease();
#endif
        /* (the main program's Sleep in the system's wait for its windows: what ends it early - the threads' jobs, a terminate - counts as an event and wakes
         * that wait, and the windows' events wake it too; it looks again every 20 ms, as the VM does, not every 5 - an idle program with a window would
         * otherwise wake 200 times a second) */
        if (pred == fire_sleepWake && !g_isThread && g_idleWait != NULL && fire_atomic_load(&g_idleOn)) slice = 20;
        if (deadlineMs && deadlineMs - now < slice) slice = deadlineMs - now;
#ifdef FIRE_TASKS
        if (taskRunning()) {
            /* (a task - a member of the main program's group too: parked until an event or its time - Sleep wakes only at its time, the other conditions are looked at again every few ms) */
            bool keyed = pred == fire_sectionGranted || pred == fire_sectionGrantedAway || pred == fire_sectionDone || pred == fire_replyDone || pred == fire_awaitDone || pred == fire_complDone || pred == fire_fdReady || pred == fire_fdOrChanReady;
            const void* key = pred == fire_sleepWake || pred == fire_tokWaitPred ? (const void*)&g_terminate : keyed || pred == fire_actorReady ? ctx : NULL;
            /* (Sleep wakes at its time, a section when it is granted or done, an awaited reply or group when it is done - notifyKey; anything else is looked
             * at again every few ms) */
            taskWaitEvent(seen, pred == fire_sleepWake || pred == fire_tokWaitPred || keyed ? deadlineMs : now + slice, key);
            strandAcquire();
            continue;
        }
        if (!g_isThread) {
            /* the main program waits: its thread runs a task that waits for a worker meanwhile (step 5a), then it looks again */
            fire_atomic_store(&g_homeSeen, fire_atomic_load(&g_evTick));
            /* (the task it lends its thread to gives it back at the deadline, and at the latest after FIRE_HOME_LEND_MS: fire_homeWanted) */
            homeUntilSet(deadlineMs && deadlineMs - now < FIRE_HOME_LEND_MS ? deadlineMs : now + FIRE_HOME_LEND_MS);
            if (homeHelp()) { strandAcquire(); continue; }
        }
#endif
        if (fire_atomic_load(&g_idleOn) && g_idleWait != NULL && fire_isMainProgram()) {
            /* (in the system's wait for the windows' events, which the scheduler's events end too: fire_idleWake after the count went up) */
            bool same;
            fire_atomic_store(&g_idleWaiting, 1);   /* (before the count: an event after it finds the flag and wakes the wait) */
            fire_mutex_lock(&g_evM);
            same = g_evCount == seen;
            fire_mutex_unlock(&g_evM);
            if (same) g_idleWait(slice);
            fire_atomic_store(&g_idleWaiting, 0);
        } else {
            fire_mutex_lock(&g_evM);
            if (g_evCount == seen) fire_cond_waitFor(&g_evCv, &g_evM, slice);
            fire_mutex_unlock(&g_evM);
        }
#ifdef FIRE_NO_GIL
        strandAcquire();
#else
        gilAcquire();
#endif
    }
}
FIRE_FN bool fire_isMainProgram(void) {
#ifdef FIRE_TASKS
    if (taskRunning()) return false;   /* (a task, a member of the main program's group too: the main program serves the windows when it waits itself) */
#endif
    return !g_isThread;
}

#ifndef FIRE_THREAD_STACK_BYTES
#define FIRE_THREAD_STACK_BYTES 0   /* 0: the platform's own default */
#endif
extern FIRE_RT_DATA fire_atomic32 g_threadsLive;   /* fire threads that have not ended */
extern FIRE_RT_DATA fire_atomic32 g_traceThreads;  /* stack traces of the native build: the fire threads started so far with a trace (`Fire #1`, ...) */
extern FIRE_RT_DATA PtrVec g_threadList;     /* ThreadSlot* */
/* unhandled exceptions of fire threads and jobs that wait for the main program: on the heap, owned by nobody (the journey of the exception, like a returned value),
 * until the main program delivers one to its `catch threads` handler, which owns it in the scope of the handler (deliverThreadExceptions). A queue with a head
 * index: taking the oldest is O(1). */
typedef struct ValueQueue { Value* items; uint32_t head, count, cap; } ValueQueue;
extern FIRE_RT_DATA ValueQueue g_pendingExc;
FIRE_FN void pendingExcPush(Value e) {
    fire_mutex_lock(&g_thrM);
    if (g_pendingExc.head + g_pendingExc.count == g_pendingExc.cap && g_pendingExc.head > 0) {   /* (the free places are in front: move down, no growing) */
        memmove(g_pendingExc.items, g_pendingExc.items + g_pendingExc.head, g_pendingExc.count * sizeof(Value));
        g_pendingExc.head = 0;
    }
    if (g_pendingExc.head + g_pendingExc.count == g_pendingExc.cap) {
        uint32_t used = g_pendingExc.count;   /* (fire_growPush grows by its own count: head is 0 here) */
        g_pendingExc.items = (Value*)fire_growPush(g_pendingExc.items, &used, &g_pendingExc.cap, sizeof(Value));
    }
    g_pendingExc.items[g_pendingExc.head + g_pendingExc.count++] = e;
    fire_mutex_unlock(&g_thrM);
}
/* Takes the oldest exception of a thread (false: none). */
FIRE_FN bool pendingExcPop(Value* e) {
    bool any;
    fire_mutex_lock(&g_thrM);
    any = g_pendingExc.count > 0;
    if (any) {
        *e = g_pendingExc.items[g_pendingExc.head++];
        if (--g_pendingExc.count == 0) g_pendingExc.head = 0;
    }
    fire_mutex_unlock(&g_thrM);
    return any;
}
/* (the exceptions that end a thread or a job wait in a list of their own until its scopes are gone - the handler of the main program must not meet an object that
 * the thread still destroys - and then go on, in their order) */
FIRE_FN void exitExcAdd(struct ValueQueue** q, Value e) {
    if (!*q) { *q = (struct ValueQueue*)fire_calloc(1, sizeof(ValueQueue)); if (!*q) allocFailed(); }
    (*q)->items = (Value*)fire_growPush((*q)->items, &(*q)->count, &(*q)->cap, sizeof(Value));
    (*q)->items[(*q)->count++] = e;
}
FIRE_FN void exitExcFlush(struct ValueQueue** q) {
    uint32_t i;
    if (!*q) return;
    for (i = 0; i < (*q)->count; i++) pendingExcPush((*q)->items[i]);
    free((*q)->items);
    free(*q);
    *q = NULL;
    fire_atomic_or(&g_attn, ATTN_MAIN);
    notifyEvent();
}
FIRE_FN uint32_t pendingExcCount(void) {
    uint32_t n;
    fire_mutex_lock(&g_thrM);
    n = g_pendingExc.count;
    fire_mutex_unlock(&g_thrM);
    return n;
}

typedef struct ThreadStart {
    void (*fn)(const Value*);
    Value* args;
    uint32_t n;
    OwnList* travel;   /* the copies that `taking` made for the thread (it adopts them into its global scope) */
    struct CancelNode* token;   /* `fire ... until x` */
    char* trailer;              /* stack traces: the line that ends the traces of the thread (malloc'ed; NULL: none) */
    fire_atomic32* done;        /* a system thread of its own: set at the very end, then the next start joins it (ThreadSlot); NULL: a task */
} ThreadStart;
/* A system thread of its own (without tasks: the VM, `fire dedicated`) in g_threadList: joined at the end of the program or - as soon as it has ended - by the
 * next `fire`, so that the stacks and records of thousands of short threads do not pile up until the end. */
typedef struct ThreadSlot { fire_thread* t; fire_atomic32 done; } ThreadSlot;
/* The line that ends the traces of the thread that the `fire` at `at` (g_traceStartAt: `main.fire:40`, set by the generated code right before it starts the
 * thread; NULL: no trace) starts now: `in thread 'Fire #1', started at main.fire:40` - numbered in the order of the starts (docs/spec/STACKTRACE.md). */
FIRE_FN char* fire_traceThreadLine(void) {
    const char* at = g_traceStartAt;
    char text[640];
    size_t n;
    char* r;
    if (!at) return NULL;
    g_traceStartAt = NULL;
    snprintf(text, sizeof text, "in thread 'Fire #%u', started at %s", (unsigned)fire_atomic_add(&g_traceThreads, 1) + 1u, at);
    n = strlen(text);
    r = (char*)fire_malloc(n + 1);
    if (r) memcpy(r, text, n + 1);
    return r;
}
FIRE_FN void sectionAbort(void);   /* the end of a thread that is still inside a section */

#ifdef FIRE_DEBUG
FIRE_RT_FN void fire_dbgThreadBegin(void);
FIRE_RT_FN void fire_dbgThreadEnd(void);
#endif
FIRE_FN void threadEntry(ThreadStart st) {
#ifdef FIRE_TASK_STATE
    fire_strandAttach();   /* (the state of this strand, before anything of it is touched) */
#endif
    g_isThread = 1;
    g_isFire = 1;
#ifndef FIRE_TASKS
    fire_stackGuardSet(NULL, 0);   /* (a system thread of its own; a task has its coroutine's stack - taskEntry) */
#endif
#ifdef FIRE_NO_GIL
    g_domReader = 1;
#endif
#ifdef FIRE_NO_GIL
    strandAcquire();   /* (not a native that waits: the worker is not blocked) */
#else
    gilAcquire();
#endif
    g_attnMask = ATTN_ALL;
#ifdef FIRE_NO_GIL
    g_attnMask |= ATTN_PEER | ATTN_DOM;
    threadRecBegin();
#endif
    g_tick = 4096;
    g_travel = st.travel;
    g_token = st.token;   /* (its count is the thread's now) */
    g_traceTrailer = st.trailer;
#ifdef FIRE_DEBUG
    fire_dbgThreadBegin();
#endif
    st.fn(st.args);
#ifdef FIRE_DEBUG
    fire_dbgThreadEnd();
#endif
    while (g_tokTop) fire_untilPop();   /* (frames that an exception left behind) */
    cancelRelease(g_token);             /* (the token of `fire ... until x`) */
    g_token = NULL;
    sectionAbort();
#ifdef FIRE_NO_GIL
    threadRecEnd();
#endif
    {   /* (the values the thread got - `taking` copies, what `handover` moved: their counts were the thread's; its body counted them for itself) */
        uint32_t i;
        for (i = 0; i < st.n; i++) release(st.args[i]);
    }
    free(st.args);
    free(g_pool.items);
    g_pool.items = NULL; g_pool.top = 0; g_pool.cap = 0;
    free(g_traceTrailer);
    g_traceTrailer = NULL;
#ifdef FIRE_SLOT_SEGMENTS
    slotSpill(0);   /* (the free slots this thread kept go back to the others) */
#endif
    exitExcFlush(&g_exitExc);   /* (the thread ended with an exception that nothing caught: its scopes, objects and what it got are gone - now the main program gets it, before the thread no longer counts as running) */
    fire_atomic_add(&g_threadsLive, (uint32_t)-1);
    notifyEvent();
#ifdef FIRE_NO_GIL
    strandRelease();
#else
    gilRelease();
#endif
#ifdef FIRE_TLS_STRUCT
    free(fire_tl());   /* the state of this task (the GIL is gone, nothing of it is used any more) */
    fire_tls_set(NULL);
#elif defined(FIRE_TASK_STATE)
    fire_strandDetach();   /* (the state of this strand: nothing of it is used any more) */
#endif
#ifndef FIRE_TASKS
    fire_stackGuardEnd();   /* (a system thread of its own: the stack of its crash handler) */
#endif
    if (st.done) fire_atomic_storeRelease(st.done, 1);   /* (nothing of the runtime is touched after this: whoever sees it may join the thread) */
}
/* What the platform starts for a fire thread. */
FIRE_FN void threadMain(void* boxed) {
    ThreadStart st = *(ThreadStart*)boxed;
    free(boxed);
    threadEntry(st);
}

/* Step 5c - a callback of the UI (an event handler, fire_bridge_windows.h) as a member of the main program's group: a task that has the main program's role
 * (its globals, the writer of the shared domain) and runs only on its thread, one member at a time, switched only where it waits. It starts at once and
 * runs until it ends or waits (Sleep, `await`, `process`); then the caller goes on - the window stays responsive - and the member goes on at the next wait
 * of the main program or at fire_groupRun (the UI loop's switch point, every Tick). Only from the main program itself (not from a member: a member that runs
 * a loop of its own - a modal window - calls its callbacks itself). false: not here - the caller calls it itself. */
#ifdef FIRE_TASKS
#define FIRE_RT_GROUP_CALL 1
/* (sync: the caller - fire_groupCall - still waits for the member; done/exc: it ended, with the exception of the handler, which goes to the caller - SPEC 8.1.4) */
/* (nf: the frame of the native below the handler's frames, linked to the caller's frames while the caller waits - a trace of the member goes on with them, as
 * the VMs' nested callbacks do; cut when the member first waits: its traces then begin at the handler) */
typedef struct GroupCall { Value lam; Value args[8]; int argc; OwnList* globalOwn; uint32_t attn; uint8_t sync, done, failed; Value exc; FireTFrame nf; } GroupCall;
FIRE_FN void groupCallMain(void* p) {
    GroupCall* c = (GroupCall*)p;
    OwnList scratch;
    int i;
    g_isThread = 0;
    g_globalOwn = c->globalOwn;
    g_attnMask = c->attn;
    g_tick = 4096;
    strandAcquire();
    ownListInit(&scratch, poolMark(), NULL);
    for (i = 0; i < c->argc; i++) adopt(c->args[i], &scratch);   /* (what came with it: its own now) */
    g_handlers = NULL;
    if (c->nf.fn) g_traceTop = &c->nf;
    fire_cbCall(c->lam, c->argc, c->args, &scratch);
    g_traceTop = NULL;
    if (g_unwind.active && g_unwind.kind == UW_DEFER && c->sync) {
        /* (the handler ended before it waited: its exception goes to the native that called it, like a callback that is no member) */
        c->exc = g_unwind.value;
        c->failed = 1;
        clearUnwind();
    }
    fire_cbReport();
    if (g_unwind.active) clearUnwind();
    leave(&scratch);
    release(c->lam);
    if (c->sync) c->done = 1;   /* (fire_groupCall frees it) */
    else free(c);
    strandRelease();
    free(g_pool.items);
    g_pool.items = NULL; g_pool.top = 0; g_pool.cap = 0;
    fire_strandDetach();
    fire_atomic_add(&g_groupLive, (uint32_t)-1);
    notifyEvent();   /* (the end of the program waits for the members) */
}
FIRE_FN bool fire_groupCall(Value lam, int argc, const Value* args) {
    GroupCall* c;
    FireTask* t;
    int i;
    if (!fire_curTask || fire_curTask != g_homeState || taskRunning() || argc > 8) return false;
    c = (GroupCall*)fire_calloc(1, sizeof(GroupCall));
    t = (FireTask*)fire_calloc(1, sizeof(FireTask));
    if (!c || !t) allocFailed();
    c->lam = lamKeep(lam);
    retain(lam);
    c->argc = argc;
    for (i = 0; i < argc; i++) {
        Owned* o = ownedOf(args[i]);
        c->args[i] = args[i];
        if (o) { if (o->owner) ownUnlink(o); }   /* (an array of the event: it travels to the member) */
        else retain(args[i]);                     /* (a string: the member's count) */
    }
    c->globalOwn = g_globalOwn;
    c->attn = g_attnMask;
    if (g_traceNat && g_traceTop) { c->nf.prev = g_traceTop; c->nf.fn = g_traceNat; }
    t->fn = groupCallMain;
    t->arg = c;
    t->heapAt = -1;
    t->group = 1;
    fire_mutex_lock(&g_sched.m);
    if (!fire_atomic_exchange(&g_schedOn, 1)) g_sched.cores = fire_plat_cores();
    if (g_sched.spareN) { t->coro = g_sched.spare[--g_sched.spareN]; fire_coro_reset(t->coro, taskEntry, t); }
    fire_mutex_unlock(&g_sched.m);
    if (!t->coro) t->coro = fire_coro_new(taskEntry, t, FIRE_TASK_STACK_BYTES);
    if (!t->coro) allocFailed();
    homeInit();
    fire_atomic_add(&g_groupLive, 1);
    strandRelease();   /* (the member has the main program's role while it runs; the package lock goes with it) */
    c->sync = 1;
    homeRun(t);
    strandAcquire();
    c->sync = 0;
    c->nf.prev = NULL; c->nf.fn = NULL;   /* (the caller goes on: the member's frames end at the handler) */
    if (c->done) {
        if (c->failed) fire_cbDefer(c->exc);
        free(c);
    }
    return true;
}
/* The UI loop's switch point (every Tick): the members of the group that are ready run until they end or wait again. */
FIRE_FN void fire_groupRun(void) {
    FireTask* t;
    if (!fire_curTask || fire_curTask != g_homeState || taskRunning() || !fire_atomic_load(&g_groupLive)) return;
    fire_mutex_lock(&g_sched.m);
    schedWakeDueLocked(fire_plat_nowMs());
    t = groupPopLocked();
    fire_mutex_unlock(&g_sched.m);
    if (!t) return;
    strandRelease();
    while (t) {
        homeRun(t);
        fire_mutex_lock(&g_sched.m);
        t = groupPopLocked();
        fire_mutex_unlock(&g_sched.m);
    }
    strandAcquire();
}
#endif

/* `await dedicated Call()`: the running task goes to a system thread of its own for the call - work that blocks in natives for long holds no worker of the
 * pool - and back to the pool after it (fire_dedicateLeave). It is the same strand, so the call has the caller's objects lent as with `await`. An
 * exception that leaves the call skips the leave: the catch that takes it outside takes the task back (fire_dedicateCaught). Nested: counted. Not on a
 * task (the main program, a thread of its own, no scheduler): nothing - that is a system thread already. */
FIRE_FN void fire_dedicateEnter(void) {
#ifdef FIRE_TASKS
    if (g_dedicated++ > 0 || !g_isThread || !taskRunning()) return;   /* (a member of the main program's group is no thread: it stays) */
    g_dedMoved = 1;
    g_dedHandlers = g_handlers;
    strandRelease();
    taskSwitchOut(TA_DEDICATE);
    strandAcquire();
#endif
}
#ifdef FIRE_TASKS
/* (the task back to the pool) */
FIRE_FN void dedicateBack(void) {
    g_dedMoved = 0;
    g_dedicated = 0;
    strandRelease();
    taskSwitchOut(TA_REQUEUE);
    strandAcquire();
}
#endif
FIRE_FN void fire_dedicateLeave(void) {
#ifdef FIRE_TASKS
    if (g_dedicated > 0 && --g_dedicated == 0 && g_dedMoved) dedicateBack();
#endif
}
#ifdef FIRE_TASKS
/* (throwValueR: a catch for an exception while the task is on its own thread - when the handler was there before the `await dedicated`, the call is left) */
FIRE_FN void fire_dedicateCaught(Handler* h) {
    Handler* x;
    for (x = g_dedHandlers; x; x = x->prev)
        if (x == h) { dedicateBack(); return; }
}
#endif

/* `fire`: starts the thread that runs `fn(args)`; `travel` (may be null) holds the copies of the `taking` values. A dedicated one (`fire dedicated`) is a
 * system thread of its own, not a task of the pool. */
FIRE_FN void fireThreadStart(void (*fn)(const Value*), const Value* args, uint32_t n, OwnList* travel, bool dedicated) {
    ThreadStart* boxed = (ThreadStart*)fire_malloc(sizeof(ThreadStart));
    uint32_t i;
    if (!boxed) allocFailed();
    boxed->fn = fn;
    boxed->args = (Value*)fire_malloc((n ? n : 1) * sizeof(Value));
    boxed->n = n;
    boxed->travel = travel;
    boxed->token = g_fireToken;   /* (`fire ... until x`: the thread follows it; a thread never follows its caller) */
    g_fireToken = NULL;
    boxed->trailer = fire_traceThreadLine();
    boxed->done = NULL;
    if (!boxed->args) allocFailed();
    for (i = 0; i < n; i++) boxed->args[i] = args[i];
    fire_atomic_add(&g_threadsLive, 1);
#ifdef FIRE_TASKS
    if (!dedicated) { taskSpawn(threadMain, boxed, FIRE_THREAD_STACK_BYTES); return; }
#else
    (void)dedicated;
#endif
    {
        ThreadSlot* slot = (ThreadSlot*)fire_calloc(1, sizeof(ThreadSlot));
        uint32_t i = 0;
        if (!slot) allocFailed();
        boxed->done = &slot->done;
        slot->t = fire_thread_start(threadMain, boxed, FIRE_THREAD_STACK_BYTES);
        fire_mutex_lock(&g_thrM);
        while (i < g_threadList.count) {   /* (the threads that have ended are joined now: they are gone, nothing waits for them) */
            ThreadSlot* old = (ThreadSlot*)g_threadList.items[i];
            if (fire_atomic_loadAcquire(&old->done)) {
                fire_thread_join(old->t);
                free(old);
                g_threadList.items[i] = g_threadList.items[--g_threadList.count];
            } else i++;
        }
        ptrVecPush(&g_threadList, slot);
        fire_mutex_unlock(&g_thrM);
    }
}
FIRE_FN void fireThread(void (*fn)(const Value*), const Value* args, uint32_t n, OwnList* travel) { fireThreadStart(fn, args, n, travel, false); }
FIRE_FN void fireThreadDedicated(void (*fn)(const Value*), const Value* args, uint32_t n, OwnList* travel) { fireThreadStart(fn, args, n, travel, true); }

/* The list that carries the copies for a new thread from the spawner to the thread. */
FIRE_FN OwnList* newTravel(void) {
    OwnList* l = (OwnList*)fire_malloc(sizeof(OwnList));
    if (!l) allocFailed();
    ownListInit(l, 0, NULL);
    return l;
}

/* The unwinding of `leave`/`terminate`/an unhandled exception: finally blocks run, no catch block matches it. */
FIRE_FN void startLeave(void) {
    g_leaving = 1;
    unwindTo(UW_LEAVE, NULL, Undef(), 0);
}

/* ---- Actors (THREADING_DESIGN 2): every method call on an actor is a message in its mailbox; `process` runs one. An actor has flag 8. ------- */
typedef Value (*MsgFn)(Value self, const Value* args, OwnList* list);
/* `await actor.M()` (docs/ROADMAP_TASKS.md section 3): the way back of a message. The home of the actor runs it at its `process` and puts the result - or the
 * exception that nothing in the method caught - here, out of its own scopes (travel); the caller waits for `done` and takes them over. */
typedef struct ActorReply {
    fire_atomic32 done;
    fire_atomic32 claim;          /* who finishes it: the home (it sets done) or the caller that gave up (terminate, cancel) - the second one frees it */
    uint8_t failed;               /* result is the exception */
    Value result;
    OwnList travel;               /* what the result (or the exception) owns between the two threads */
} ActorReply;
typedef struct Msg { MsgFn fn; Value* args; uint32_t n; OwnList* own; ActorReply* reply; } Msg;   /* own: what the message owns (its unclaimed arguments, SPEC 2.4) */
/* A ring queue of messages; home: the strand that made the actor (there `await a.M()` runs the method at once - waiting for itself would never end). */
typedef struct Mailbox { Msg* items; uint32_t head, count, cap; const void* home; } Mailbox;
#define fire_strandKey() ((const void*)&g_unwind)
extern FIRE_RT_DATA PtrMap g_mailboxes;   /* Obj* -> Mailbox* */
FIRE_FN void mailboxPush(Mailbox* b, Msg m) {
    if (b->count == b->cap) {
        uint32_t cap = b->cap ? b->cap * 2 : 8, i;
        Msg* items = (Msg*)fire_malloc(cap * sizeof(Msg));
        if (!items) allocFailed();
        for (i = 0; i < b->count; i++) items[i] = b->items[(b->head + i) % b->cap];
        free(b->items);
        b->items = items; b->head = 0; b->cap = cap;
    }
    b->items[(b->head + b->count) % b->cap] = m;
    b->count++;
}
FIRE_FN Msg mailboxPop(Mailbox* b) {
    Msg m = b->items[b->head];
    b->head = (b->head + 1) % b->cap;
    b->count--;
    return m;
}
FIRE_FN Mailbox* mailboxOf(Obj* o) {
    void** slot;
    Mailbox* b;
    fire_mutex_lock(&g_mailboxM);
    slot = ptrMapFind(&g_mailboxes, o);
    b = slot ? (Mailbox*)*slot : NULL;
    fire_mutex_unlock(&g_mailboxM);
    return b;
}
FIRE_FN void markActor(Value v) {
    Obj* o = asObj(v);
    Mailbox* b = (Mailbox*)fire_calloc(1, sizeof(Mailbox));
    if (!b) allocFailed();
    o->h.flags |= 8;
    b->home = fire_strandKey();
    fire_mutex_lock(&g_mailboxM);
    ptrMapPut(&g_mailboxes, o, b);
    fire_mutex_unlock(&g_mailboxM);
}
/* A call of an actor's method: it does not run, it is queued (the arguments travel with the message and are released after it ran). */
FIRE_FN bool actorPost(Value self, MsgFn fn, const Value* args, uint32_t n, ActorReply* reply) {
    Mailbox* b = mailboxOf(asObj(self));
    Msg m;
    uint32_t i;
    if (!b) return false;
    m.fn = fn;
    m.args = (Value*)fire_malloc((n ? n : 1) * sizeof(Value));
    m.n = n;
    m.own = NULL;
    m.reply = reply;
    if (!m.args) allocFailed();
    for (i = 0; i < n; i++) {
        Owned* o = ownedOf(args[i]);
        m.args[i] = strCross(args[i]);   /* (the actor's home is another thread) */
        retain(m.args[i]);
        /* an unclaimed argument (a `new`, a call result, a copy - it travels in the argument list of the call) belongs to the message until it runs */
        if (o && o->owner && o->owner->mark == AL_MARK) {
            if (!m.own) { m.own = (OwnList*)fire_malloc(sizeof(OwnList)); if (!m.own) allocFailed(); *m.own = scopeList(0xFFFFFFFFu); }
            ownUnlink(o);
            ownLink(m.own, o);
        }
    }
    fire_mutex_lock(&g_mailboxM);
    mailboxPush(b, m);
    fire_mutex_unlock(&g_mailboxM);
    notifyKey(asObj(self));   /* (who waits in `process` for this actor) */
    return true;
}
FIRE_FN void actorSend(Value self, MsgFn fn, const Value* args, uint32_t n) { actorPost(self, fn, args, n, NULL); }
/* `await a.M()` on this strand: is it the home of the actor (then the method runs at once, like a call)? */
FIRE_FN bool actorAtHome(Value self) {
    Mailbox* b = mailboxOf(asObj(self));
    return !b || b->home == fire_strandKey();
}
FIRE_FN bool fire_replyDone(void* ctx) { return fire_atomic_loadAcquire(&((ActorReply*)ctx)->done) != 0; }
/* (what a finished reply holds, for nobody: the caller gave up) */
FIRE_FN void replyDrop(ActorReply* rp) {
    Owned* o = ownedOf(rp->result);
    if (o && o->owner == &rp->travel) ownUnlink(o);
    else if (!o && isRef(rp->result)) release(rp->result);
    destroyList(&rp->travel);
    free(rp);
}
/* The home is done with a reply: the caller takes it over (done) - or, when it gave up already, it is freed here. */
FIRE_FN void fire_replyFinish(ActorReply* rp) {
    if (fire_atomic_exchange(&rp->claim, 1) == 1) { replyDrop(rp); return; }
    fire_atomic_storeRelease(&rp->done, 1);
    notifyKey(rp);   /* (only the address: the caller may free it at once) */
}
/* The caller gives a reply up (terminate, its token cancelled): the home frees it when it is done - or the home is just finishing it, then the caller does. */
FIRE_FN void fire_replyAbandon(ActorReply* rp) {
    if (fire_atomic_exchange(&rp->claim, 1) == 0) return;
    while (!fire_replyDone(rp)) FIRE_PLAT_YIELD();
    replyDrop(rp);
}
FIRE_FN bool blockUntilServing(bool (*pred)(void*), void* ctx, bool stopOnTerminate, int64_t deadlineMs);
/* (the wait of the caller for a reply: until it is done, the program terminates (false) or the caller's token is cancelled (true, not done)) */
FIRE_FN bool fire_waitReply(ActorReply* reply) {
    CancelNode* token = fire_curToken();
    if (token) {
        TokWait w;
        int64_t limit = cancelDeadline(token);
        w.pred = fire_replyDone; w.ctx = reply; w.token = token;
        if (cancelState(token)) return true;
        return g_isThread ? blockUntil(fire_tokWaitPred, &w, true, limit) || cancelState(token) : blockUntilServing(fire_tokWaitPred, &w, true, limit) || cancelState(token);
    }
    return g_isThread ? blockUntil(fire_replyDone, reply, true, 0) : blockUntilServing(fire_replyDone, reply, true, 0);
}
FIRE_FN bool blockUntilServing(bool (*pred)(void*), void* ctx, bool stopOnTerminate, int64_t deadlineMs);
FIRE_FN int32_t sectionYieldBegin(void);
FIRE_FN void sectionYieldEnd(int32_t held);
/* `await a.M()` from another strand: the message with a way back; this strand waits (a task parks) until the home ran it. Returns the result like a call
 * (the caller adopts it), or throws the exception of the method here. */
FIRE_FN Value actorAwait(Value self, MsgFn fn, const Value* args, uint32_t n) {
    ActorReply* reply = (ActorReply*)fire_malloc(sizeof(ActorReply));
    int32_t held;
    bool ok, failed;
    Value r;
    Owned* o;
    if (!reply) allocFailed();
    fire_atomic_store(&reply->done, 0);
    fire_atomic_store(&reply->claim, 0);
    reply->failed = 0;
    reply->result = Undef();
    ownListInit(&reply->travel, 0, NULL);
    if (!actorPost(self, fn, args, n, reply)) { free(reply); return Undef(); }
    held = sectionYieldBegin();   /* (a section held here would stop the home - the main program - from running the message) */
    ok = fire_waitReply(reply);
    sectionYieldEnd(held);
    if (!ok) { fire_replyAbandon(reply); startLeave(); return Undef(); }   /* (terminate: the message may still run - the home frees it then) */
    if (!fire_replyDone(reply)) { fire_replyAbandon(reply); fire_throwCancelled(cancelState(fire_curToken())); return Undef(); }   /* (cancelled: the same) */
    r = reply->result;
    failed = reply->failed != 0;
    o = ownedOf(r);
    if (o && o->owner == &reply->travel) ownUnlink(o);   /* (travels to the caller like a returned value: its adopt takes it) */
    destroyList(&reply->travel);
    free(reply);
    if (failed && r.kind == K_Class) fire_traceAwaitedHere(asObj(r));   /* (where it is awaited: a section of its trace) */
    if (failed) return throwValueR(r, false);
    return r;
}
/* (the method's result for the caller: what the call made goes over, what the actor keeps - a field, a global - as a copy; the strings it owns as copies) */
FIRE_FN void replyCrossTree(Owned* h) {
    uint32_t k;
    Value* items = NULL;
    uint32_t n = 0;
    if (h->okind == O_Object) { items = objFields((Obj*)h); n = ((Obj*)h)->nfields; }
    else if (h->okind == O_Array && arrValues((Arr*)h)) { items = arrItems((Arr*)h); n = ((Arr*)h)->length; }
    for (k = 0; k < n; k++) {
        Owned* c;
        strCrossAt(&items[k]);
        c = ownedOf(items[k]);
        if (c && c->owner && c->owner->holder == h) replyCrossTree(c);
    }
}
FIRE_FN void lamSetHome(Lam* l, const Lam* from);
FIRE_FN Value replyResult(Value r, OwnList* msgOwn, OwnList* travel, OwnList* list) {
    Owned* o = ownedOf(r);
    if (r.kind == K_Lambda && !lamOf(r)->home && lamOf(r)->on.kind == K_Class) lamSetHome(lamOf(r), lamOf(r));   /* (a bound lambda in the result: its calls come back here) */
    if (r.kind == K_Class && leafAlive(r) && (asObj(r)->h.flags & 8)) return r;   /* (an actor - a field of the actor, a registry of actors: its reference, like `fire with`) */
    if (o) {
        if (o->owner && o->owner != msgOwn) { r = copyValue(r, true, list); o = ownedOf(r); }
        if (!o) return r;
        if (o->owner) ownUnlink(o);
        ownLink(travel, o);
        replyCrossTree(o);
        return r;
    }
    if (r.kind == K_String) { Value c = strCross(r); retain(c); return c; }
    if (isRef(r)) retain(r);
    return r;
}
/* ---- Completion (docs/ROADMAP_TASKS.md section 6): a value that another task delivers. A node is an int handle like a CancelNode, counted (every Completion
 * object of the program holds one count). The first Set/Fail takes `claim`, copies the value into `travel` (strings as copies for another thread) and then
 * sets `done`; from then on the value does not change, and every Wait gets a copy of it for its own scope. */
typedef struct ComplNode {
    fire_atomic32 refs;
    fire_atomic32 claim;
    fire_atomic32 done;           /* 1 set, 2 failed (value is the exception) */
    Value value;
    OwnList travel;               /* what the value owns, between the threads */
} ComplNode;
FIRE_FN ComplNode* complOf(Value h) { return h.kind == K_Int ? (ComplNode*)(intptr_t)h.i : NULL; }
FIRE_FN bool fire_complDone(void* ctx) { return fire_atomic_loadAcquire(&((ComplNode*)ctx)->done) != 0; }
/* (a copy for the scope `owner` of another thread: objects, arrays and buffers deep, their strings as copies; a string as a copy with no count yet; an
 * actor stays itself - its reference may go to any thread) */
FIRE_FN Value complCopy(Value v, OwnList* owner) {
    if (v.kind == K_String) return strCross(v);
    if (v.kind == K_Class && leafAlive(v) && (asObj(v)->h.flags & 8)) return v;   /* (an actor: its reference, like `fire with`) */
    if ((v.kind == K_Class && leafAlive(v)) || ((v.kind == K_Array || v.kind == K_Buffer) && ownedOf(v))) {
        DeepCopier c;
        Value r;
        copierInit(&c, owner);
        c.noCopy = true;
        c.cross = true;
        r = copierRun(&c, v);
        copierFree(&c);
        return r;
    }
    return deepCopy(v, owner);
}
FIRE_FN Value fire_completion_new(void) {
    ComplNode* n = (ComplNode*)fire_calloc(1, sizeof(ComplNode));
    if (!n) allocFailed();
    fire_atomic_store(&n->refs, 1);
    n->value = Undef();
    ownListInit(&n->travel, 0, NULL);
    return Int((int64_t)(intptr_t)n);
}
FIRE_FN Value fire_completion_ref(Value h) { ComplNode* n = complOf(h); if (n) fire_atomic_add(&n->refs, 1); return n ? h : Int(0); }
FIRE_FN Value fire_completion_release(Value h) {
    ComplNode* n = complOf(h);
    if (!n || fire_atomic_addAcqRel(&n->refs, (uint32_t)-1) != 1) return Undef();
    if (n->value.kind == K_String) release(n->value);
    destroyList(&n->travel);
    free(n);
    return Undef();
}
FIRE_FN Value fire_completion_done(Value h) { ComplNode* n = complOf(h); return Bool(n && fire_complDone(n)); }
FIRE_FN Value fire_completion_set(Value h, Value v, Value failed) {
    ComplNode* n = complOf(h);
    Value c;
    if (!n) return Bool(false);
    if (!noCopyFree(v, "Completion.Set")) return Undef();
    if (fire_atomic_exchange(&n->claim, 1) != 0) return Bool(false);
    c = complCopy(v, &n->travel);
    if (c.kind == K_String) retain(c);
    n->value = c;
    fire_atomic_storeRelease(&n->done, failed.kind == K_Bool && failed.i ? 2 : 1);
    notifyEventAll();   /* (every wait looks again - those with a token and those parked on the node's address) */
    return Bool(true);
}
/* `Completion.Wait(limit)`: parks the task (a thread waits) until the value is there, the token of the task is cancelled or `limit` ran out
 * (TimeoutException); then a copy of the value for `list`, or the copy of the exception is thrown. */
FIRE_FN Value fire_completion_wait(Value h, Value limit, OwnList* list) {
    ComplNode* n = complOf(h);
    int64_t deadline = 0;
    Value r;
    if (!n) return Undef();
    if (limit.kind != K_Undefined) {
        int64_t ticks;
        if (!timeTicksOf(limit, &ticks)) return fireError("ArgumentException", "Wait expects a time value (5s, 200ms) or undefined.");
        deadline = steadyMs() + (ticks + TICKS_PER_MS - 1) / TICKS_PER_MS;
        if (deadline == 0) deadline = 1;
    }
    if (!fire_complDone(n)) {
        CancelNode* token = fire_curToken();
        int64_t until = deadline;
        int32_t held;
        int state;
        if (token) {
            int64_t t = cancelDeadline(token);
            if ((state = cancelState(token)) != 0) { fire_throwCancelled(state); return Undef(); }
            if (t && (!until || t < until)) until = t;
        }
        held = sectionYieldBegin();   /* (a section held here would stop the main program - maybe the one that sets the value) */
        if (token) {
            TokWait w;
            w.pred = fire_complDone; w.ctx = n; w.token = token;
            if (g_isThread) blockUntil(fire_tokWaitPred, &w, true, until); else blockUntilServing(fire_tokWaitPred, &w, true, until);
        } else if (g_isThread) blockUntil(fire_complDone, n, true, until);
        else blockUntilServing(fire_complDone, n, true, until);
        sectionYieldEnd(held);
        if (!fire_complDone(n)) {
            if (token && (state = cancelState(token)) != 0) { fire_throwCancelled(state); return Undef(); }
            if (deadline && steadyMs() >= deadline) { fire_throwCancelled(2); return Undef(); }
            startLeave();   /* (terminate) */
            return Undef();
        }
    }
    fire_mutex_lock(&g_cancelM);   /* (the waits copy one after the other) */
    r = complCopy(n->value, list);
    fire_mutex_unlock(&g_cancelM);
    if (r.kind == K_String && refOf(r)->rc != IMMORTAL) { retain(r); poolPush(refOf(r)); }
    if (fire_atomic_loadAcquire(&n->done) == 2 && r.kind == K_Class) {
        fire_traceAwaitedHere(asObj(r));   /* (where it is awaited: a section of its trace) */
        return throwValueR(r, false);
    }
    return r;
}

/* ---- Waiting for a socket (docs/ROADMAP_HTTP.md step 0): `__fd_wait(fd, events, ms)` parks the task until the socket `fd` (of the net package: its
 * __NetNativeHandle) is ready - bit 1 readable, bit 2 writable -, `ms` ran out (0) or the token of the task is cancelled (the exception). One poller thread
 * per program waits for all of them with poll()/WSAPoll (and a pipe or a socket of its own to be woken when the set changes) and wakes the tasks; nobody
 * polls. Only where the threads of the platform are system threads (FIRE_PLAT_PARALLEL: posix, Windows - not the green threads, not FreeRTOS); elsewhere
 * (the boards, the simulator, FIRE_NO_FD_POLL) the result is -1 and the net package waits as before (it asks and sleeps). */
typedef struct FdWaiter { fire_atomic32 ready; int64_t fd; short events; bool token; struct FdWaiter* next; } FdWaiter;
FIRE_FN bool fire_fdReady(void* ctx) { return fire_atomic_loadAcquire(&((FdWaiter*)ctx)->ready) != 0; }
#if !defined(FIRE_NO_FD_POLL) && defined(FIRE_PLAT_PARALLEL) && (defined(_WIN32) || defined(__unix__) || defined(__APPLE__)) && !defined(FIRE_NET_LWIP)
#define FIRE_FD_POLL 1
#if defined(_WIN32)
#include <winsock2.h>
typedef WSAPOLLFD fire_pollfd;
#define FIRE_POLL_IN POLLRDNORM
#define FIRE_POLL_OUT POLLWRNORM
#define fire_pollCall(a, n, ms) WSAPoll((a), (ULONG)(n), (ms))
#else
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
typedef struct pollfd fire_pollfd;
#define FIRE_POLL_IN POLLIN
#define FIRE_POLL_OUT POLLOUT
#define fire_pollCall(a, n, ms) poll((a), (nfds_t)(n), (ms))
#endif
typedef struct FdPoller {
    fire_mutex m;
    FdWaiter* head;
#if defined(_WIN32)
    SOCKET wake;                  /* a UDP socket connected to itself: a datagram wakes the poll */
#else
    int wake[2];                  /* a pipe */
#endif
} FdPoller;
FIRE_FN void fdPollWake(FdPoller* p) {
    char b = 1;
#if defined(_WIN32)
    send(p->wake, &b, 1, 0);
#else
    ssize_t r = write(p->wake[1], &b, 1);
    (void)r;
#endif
}
FIRE_FN void fdPollDrain(FdPoller* p) {
    char b[64];
#if defined(_WIN32)
    while (recv(p->wake, b, sizeof b, 0) > 0) {}
#else
    while (read(p->wake[0], b, sizeof b) > 0) {}
#endif
}
/* (the poller thread: polls the wake channel and every waiting socket; what is ready is taken out of the list and its task woken) */
FIRE_FN void fdPollLoop(void* arg) {
    FdPoller* p = (FdPoller*)arg;
    fire_pollfd* fds = NULL;
    FdWaiter** who = NULL;
    uint32_t cap = 0;
    for (;;) {
        uint32_t n = 1, i;
        FdWaiter* w;
        bool all = false;
        uint32_t nk = 0;
        fire_mutex_lock(&p->m);
        for (w = p->head; w; w = w->next) n++;
        if (n > cap) {
            uint32_t c = n * 2;
            fire_pollfd* nf = (fire_pollfd*)fire_realloc(fds, c * sizeof(fire_pollfd));
            FdWaiter** nw = (FdWaiter**)fire_realloc(who, c * sizeof(FdWaiter*));
            if (!nf || !nw) { fire_mutex_unlock(&p->m); outOfMemory(); }
            fds = nf; who = nw; cap = c;
        }
        memset(fds, 0, n * sizeof(fire_pollfd));
#if defined(_WIN32)
        fds[0].fd = p->wake;
#else
        fds[0].fd = p->wake[0];
#endif
        fds[0].events = FIRE_POLL_IN;
        who[0] = NULL;
        for (i = 1, w = p->head; w; w = w->next, i++) {
#if defined(_WIN32)
            fds[i].fd = (SOCKET)w->fd;
#else
            fds[i].fd = (int)w->fd;
#endif
            fds[i].events = (short)(((w->events & 1) ? FIRE_POLL_IN : 0) | ((w->events & 2) ? FIRE_POLL_OUT : 0));
            who[i] = w;
        }
        fire_mutex_unlock(&p->m);
        if (fire_pollCall(fds, n, -1) < 0) { fire_plat_sleepMs(1); continue; }
        if (fds[0].revents) fdPollDrain(p);
        fire_mutex_lock(&p->m);
        for (i = 1; i < n; i++) {
            FdWaiter** link;
            short r = fds[i].revents;
            if (!r) continue;
            for (link = &p->head; *link && *link != who[i]; link = &(*link)->next) {}
            if (!*link) continue;   /* (it stopped waiting meanwhile: never touched again) */
            *link = who[i]->next;
            if (who[i]->token) all = true;   /* (a wait with a token is woken by every event - read before `ready`: then the waiter may be gone) */
            else who[nk++] = who[i];          /* (the others by their address) */
            fire_atomic_storeRelease(&who[i]->ready, ((r & (FIRE_POLL_IN | POLLHUP | POLLERR | POLLNVAL)) ? 1 : 0) | ((r & (FIRE_POLL_OUT | POLLHUP | POLLERR | POLLNVAL)) ? 2 : 0));
        }
        fire_mutex_unlock(&p->m);
        if (all) notifyEventAll();
        for (i = 0; i < nk; i++) notifyKey(who[i]);
    }
}
/* The poller of the program, started at the first wait (NULL: it could not be made - then the caller waits as before). */
FIRE_FN FdPoller* fire_fdPoller(void) {
    static fire_atomic32 state;   /* 0 none, 1 being made, 2 there, 3 failed */
    static FdPoller poller;
    uint32_t st = fire_atomic_loadAcquire(&state);
    if (st == 2) return &poller;
    if (st == 3) return NULL;
    if (fire_atomic_exchange(&state, 1) == 0) {
        bool ok;
        fire_mutex_init(&poller.m);
        poller.head = NULL;
#if defined(_WIN32)
        {
            WSADATA wsa;
            struct sockaddr_in a;
            int len = sizeof a;
            u_long nb = 1;
            ok = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
            poller.wake = ok ? socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP) : INVALID_SOCKET;
            memset(&a, 0, sizeof a);
            a.sin_family = AF_INET;
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            ok = poller.wake != INVALID_SOCKET && bind(poller.wake, (struct sockaddr*)&a, sizeof a) == 0 && getsockname(poller.wake, (struct sockaddr*)&a, &len) == 0
                 && connect(poller.wake, (struct sockaddr*)&a, sizeof a) == 0 && ioctlsocket(poller.wake, FIONBIO, &nb) == 0;
        }
#else
        ok = pipe(poller.wake) == 0;
        if (ok) {
            fcntl(poller.wake[0], F_SETFL, fcntl(poller.wake[0], F_GETFL) | O_NONBLOCK);
            fcntl(poller.wake[1], F_SETFL, fcntl(poller.wake[1], F_GETFL) | O_NONBLOCK);
        }
#endif
        if (ok) fire_thread_detach(fire_thread_start(fdPollLoop, &poller, 65536));
        fire_atomic_storeRelease(&state, ok ? 2 : 3);
        return ok ? &poller : NULL;
    }
    while ((st = fire_atomic_loadAcquire(&state)) == 1) FIRE_PLAT_YIELD();
    return st == 2 ? &poller : NULL;
}
#endif
/* (a fire thread that waits in a channel or for a socket: when it is all of them, nobody goes on - see mainFinish) */
extern FIRE_RT_DATA fire_atomic32 g_idleThreads;
FIRE_FN void stillEnter(void) { if (g_isFire) { fire_atomic_add(&g_idleThreads, 1); notifyEvent(); } }
FIRE_FN void stillLeave(void) { if (g_isFire) fire_atomic_add(&g_idleThreads, (uint32_t)-1); }
/* (set by mainFinish when the threads that are left stand still: a fire thread that waits in `process` for an empty mailbox then ends like with `leave`) */
extern FIRE_RT_DATA fire_atomic32 g_standstill;
extern FIRE_RT_DATA fire_atomic32 g_fdWaiters;   /* (the threads that wait for a socket - counted in g_idleThreads too) */
/* (__fd_wait(fd, events, ms, channel): the socket or a channel - what a channel's Send wakes (notifyEventAll wakes the keyed waits too), the socket the poller
 * by the waiter's address, the first member) */
typedef struct FdChanWait { FdWaiter w; void* chan; } FdChanWait;
FIRE_FN bool fire_chanCanReceive(void* c);
FIRE_FN bool fire_fdOrChanReady(void* ctx) { FdChanWait* c = (FdChanWait*)ctx; return fire_fdReady(&c->w) || (c->chan && fire_chanCanReceive(c->chan)); }
FIRE_FN Value fire_fd_wait_core(Value fdv, Value ev, Value msv, void* chan);
FIRE_FN Value fire_fd_wait(Value fdv, Value ev, Value msv) { return fire_fd_wait_core(fdv, ev, msv, NULL); }
/* `__fd_wait(fd, events, ms, channel)`: also ends when the channel (its node handle) has something or is closed - bit 4 of the result (Http.WebSocket:
 * the task that owns the socket sends what other tasks put into its outbox while it waits for the next message). */
FIRE_FN Value fire_fd_wait_or(Value fdv, Value ev, Value msv, Value chv) {
    void* chan = chv.kind == K_Int && chv.i ? (void*)(intptr_t)chv.i : NULL;
    return fire_fd_wait_core(fdv, ev, msv, chan);
}
FIRE_FN Value fire_fd_wait_core(Value fdv, Value ev, Value msv, void* chan) {
#ifdef FIRE_FD_POLL
    FdPoller* p;
    FdChanWait cw;
    FdWaiter** link;
    CancelNode* token;
    int64_t deadline = 0, until;
    int64_t ms = msv.kind == K_Int ? msv.i : msv.kind == K_Float ? (int64_t)msv.f : -1;
    int32_t held;
    int state;
    bool listed;
    if (fdv.kind != K_Int || fdv.i < 0 || ev.kind != K_Int || (ev.i & 3) == 0) return Int(-1);
    if (chan && fire_chanCanReceive(chan)) return Int(4);
    if (ms == 0) return Int(0);
    if (!(p = fire_fdPoller())) return Int(-1);
    cw.chan = chan;
#define w cw.w
    token = fire_curToken();
    if (token && (state = cancelState(token)) != 0) { fire_throwCancelled(state); return Undef(); }
    if (ms > 0) deadline = steadyMs() + ms;
    until = deadline;
    if (token) { int64_t t = cancelDeadline(token); if (t && (!until || t < until)) until = t; }
    w.fd = fdv.i;
    w.events = (short)(ev.i & 3);
    w.token = token != NULL;
    fire_atomic_store(&w.ready, 0);
    fire_mutex_lock(&p->m);
    w.next = p->head;
    p->head = &w;
    fire_mutex_unlock(&p->m);
    fdPollWake(p);
    held = sectionYieldBegin();
    stillEnter();
    fire_atomic_add(&g_fdWaiters, 1);   /* (a socket can still bring work from outside: no standstill ends the waits in `process` meanwhile) */
    if (token) {
        TokWait tw;
        tw.pred = fire_fdOrChanReady; tw.ctx = &cw; tw.token = token;
        if (g_isThread) blockUntil(fire_tokWaitPred, &tw, true, until); else blockUntilServing(fire_tokWaitPred, &tw, true, until);
    } else if (g_isThread) blockUntil(fire_fdOrChanReady, &cw, true, until);
    else blockUntilServing(fire_fdOrChanReady, &cw, true, until);
    fire_atomic_add(&g_fdWaiters, (uint32_t)-1);
    stillLeave();
    sectionYieldEnd(held);
    fire_mutex_lock(&p->m);
    for (link = &p->head; *link && *link != &w; link = &(*link)->next) {}
    listed = *link != NULL;
    if (listed) *link = w.next;
    fire_mutex_unlock(&p->m);
    if (listed) fdPollWake(p);   /* (the poller forgets the socket) */
    if (fire_fdReady(&w) || (chan && fire_chanCanReceive(chan)))
        return Int((int64_t)fire_atomic_loadAcquire(&w.ready) | (chan && fire_chanCanReceive(chan) ? 4 : 0));
    if (token && (state = cancelState(token)) != 0) { fire_throwCancelled(state); return Undef(); }
    if (deadline && steadyMs() >= deadline) return Int(0);
    startLeave();   /* (terminate) */
    return Undef();
#undef w
#else
    (void)fdv; (void)ev; (void)msv;
    if (chan && fire_chanCanReceive(chan)) return Int(4);
    return Int(-1);
#endif
}

#ifdef FIRE_EXCEPTIONS
/* (the catch of the exceptions that nothing in an awaited method caught: they go back to the caller, not to the handlers around `process`) */
typedef struct ReplyCatch { Handler h; Value exc; uint8_t caught; } ReplyCatch;
static const int32_t fire_replyCatchTypes[1] = { -1 };
static const HandlerInfo fire_replyCatchInfo = { 1, fire_replyCatchTypes, 0, NULL };
FIRE_FN void fire_replyCatch(void* ctx, uint32_t index, Value exception) {
    ReplyCatch* c = (ReplyCatch*)ctx;
    (void)index;
    c->exc = exception;
    c->caught = 1;
    clearPending(exception);
    exitJump(&c->h, 0);
}
#endif
/* (`process`: a message with a way back) */
FIRE_FN void processReplyMsg(Value v, Msg* m, OwnList* list) {
    ActorReply* rp = m->reply;
    Value r;
#ifdef FIRE_EXCEPTIONS
    ReplyCatch c;
    c.caught = 0;
    c.exc = Undef();
    c.h.info = &fire_replyCatchInfo;
    c.h.fn = fire_replyCatch;
    c.h.ctx = &c;
    pushHandler(&c.h);
#endif
    r = m->fn(v, m->args, list);
#ifdef FIRE_EXCEPTIONS
    if (g_handlers == &c.h) popHandler();
    if (c.caught) {
        Owned* e;
        if (g_unwind.active && g_unwind.kind == UW_JUMP && g_unwind.target == &c.h) clearUnwind();
        e = ownedOf(c.exc);
        if (e) {
            if (e->owner) ownUnlink(e);
            ownLink(&rp->travel, e);
            replyCrossTree(e);
        }
        rp->result = c.exc;
        rp->failed = 1;
    } else
#endif
    if (!g_unwind.active) rp->result = replyResult(r, m->own, &rp->travel, list);
    if (m->own) { transferOut(r, m->own); leave(m->own); free(m->own); }
    {
        uint32_t i;
        for (i = 0; i < m->n; i++) release(m->args[i]);
    }
    free(m->args);
    adopt(r, list);
    fire_replyFinish(rp);
}
FIRE_FN void actorFree(Obj* o) {
    Mailbox* b = mailboxOf(o);
    uint32_t i;
    if (!b) return;
    fire_mutex_lock(&g_mailboxM);
    ptrMapRemove(&g_mailboxes, o);
    fire_mutex_unlock(&g_mailboxM);
    while (b->count) {
        Msg m = mailboxPop(b);
        for (i = 0; i < m.n; i++) release(m.args[i]);
        free(m.args);
        if (m.own) { leave(m.own); free(m.own); }
        if (m.reply) fire_replyFinish(m.reply);   /* (the waiting caller gets undefined) */
    }
    free(b->items);
    free(b);
}
FIRE_FN bool fire_actorReady(void* ctx) {
    bool ready;
    void** slot;
    fire_mutex_lock(&g_mailboxM);
    slot = ptrMapFind(&g_mailboxes, ctx);
    ready = !slot || ((Mailbox*)*slot)->count > 0;
    fire_mutex_unlock(&g_mailboxM);
    return ready;
}
/* (`process` in a fire thread: a message is there, or the program ends in a standstill - nobody can send one any more) */
FIRE_FN bool fire_actorReadyOrStill(void* ctx) { return fire_atomic_loadAcquire(&g_standstill) != 0 || fire_actorReady(ctx); }
/* `process x` / `try process x`: runs one message of the actor. 1: a message ran; 0: none there (`try`); -1: terminate cut the wait short, or the program
 * ends in a standstill (the thread leaves). A fire thread that waits for a message counts as standing still, like a wait in a channel (mainFinish). */
FIRE_FN int processMsg(Value v, bool blocking, OwnList* list) {
    Obj* a;
    Mailbox* b;
    Msg m;
    Value r;
    uint32_t i;
    if (v.kind != K_Class) { kindError(blocking ? "process on a value of type %s which is not an object." : "try process on a value of type %s which is not an object.", v.kind); return 0; }
    if (!(asObj(v)->h.flags & 8)) {
        char text[200];
        snprintf(text, sizeof text, "'process'/'try process' on an instance of '%s', which is not an actor.", className(asObj(v)->cls));
        fireError("ArgumentException", text);
        return 0;
    }
    a = asObj(v);
    if (!fire_actorReady(a)) {
        if (!blocking) return 0;
        if (!g_isFire) { if (!blockUntil(fire_actorReady, a, true, 0)) { startLeave(); return -1; } }
        else {
            bool woken;
            stillEnter();
            woken = blockUntil(fire_actorReadyOrStill, a, true, 0);
            stillLeave();
            if (!woken || !fire_actorReady(a)) { startLeave(); return -1; }
        }
    }
    b = mailboxOf(a);
    if (!b) return 0;
    fire_mutex_lock(&g_mailboxM);
    m = mailboxPop(b);
    fire_mutex_unlock(&g_mailboxM);
    if (m.reply) { processReplyMsg(v, &m, list); return 1; }
    r = m.fn(v, m.args, list);
    /* what the message owned and the method did not keep dies with the call */
    if (m.own) { transferOut(r, m.own); leave(m.own); free(m.own); }
    for (i = 0; i < m.n; i++) release(m.args[i]);
    free(m.args);
    adopt(r, list);
    return 1;
}

/* ---- The shared domain of the globals (THREADING_DESIGN 7) -----------------------------------------------------------------------
 * Everything the global scope of the main program owns - objects, their owned objects, the arrays they hold - is the shared domain (flag 64) as soon as there
 * is a fire thread. A thread reads it directly, but changes it only inside a *section*: it queues a request and waits until the main program grants it (at a
 * safe point, or at `sync globals` with `#nosync`); the main program then waits until the section ends, so there is one writer at a time. A method call on an
 * object of the domain is one section as a whole. */
#define F_SHARED ((uint8_t)64)
extern FIRE_RT_DATA OwnList* g_domainRoot;   /* the global scope of the main program */
FIRE_FN void markOwnedShared(Owned* c);
/* A buffer of the domain carries the flag too (docs/language/15-threads-and-actors.md "Global buffers: shared memory"): not for its elements - a thread
 * reads and writes them without the lock (bufOf does not look at the flag) - but for what the domain means otherwise: a native that gets it holds the read
 * side (fire_natArg), a thread cannot hand it over, and its memory outlives an access of another thread when it is destroyed (bufRetire). */
FIRE_FN void markBufShared(Value v) { if (v.kind == K_Buffer && leafAlive(v)) ((Buf*)v.p)->h.flags |= F_SHARED; }
/* (the flag of an object or array of the domain, in its slot too - see slotDomGet) */
#ifdef FIRE_SLOT_DOM
#define FIRE_MARK_SHARED(h) do { (h)->flags |= F_SHARED; slotDomSet((h)->slot, 1); } while (0)
#else
#define FIRE_MARK_SHARED(h) ((h)->flags |= F_SHARED)
#endif
FIRE_FN void markArrayShared(Arr* a) {
    uint32_t i;
    if (a->h.flags & F_SHARED) return;
    FIRE_MARK_SHARED(&a->h);
    if (!arrValues(a)) return;   /* (a packed array holds numbers only) */
    for (i = 0; i < a->length; i++) {
        refShare(arrItems(a)[i]);
        if (arrItems(a)[i].kind == K_Array && ownedOf(arrItems(a)[i])) markArrayShared(arrOf(arrItems(a)[i]));
        markBufShared(arrItems(a)[i]);
    }
}
FIRE_FN void markOwnedShared(Owned* c) {
    if (c->okind == O_Object) {
        Obj* o = (Obj*)c;
        Owned* k;
        uint32_t i;
        if (o->h.flags & F_SHARED) return;
        FIRE_MARK_SHARED(&o->h);
        for (k = objOwnedHead(o); k; k = k->next) markOwnedShared(k);
        for (i = 0; i < o->nfields; i++) {
            refShare(objFields(o)[i]);
            if (objFields(o)[i].kind == K_Array && ownedOf(objFields(o)[i])) markArrayShared(arrOf(objFields(o)[i]));
            markBufShared(objFields(o)[i]);
        }
    } else if (c->okind == O_Array) markArrayShared((Arr*)c);
    else if (c->okind == O_Buffer) c->flags |= F_SHARED;
}
FIRE_FN void domainLink(OwnList* list, Owned* o) {
    if (list == g_domainRoot || (list->holder && (list->holder->flags & F_SHARED))) markOwnedShared(o);
}
/* The first `fire`: from now on what the global scope owns is shared. */
#ifdef FIRE_STR_CROSS
extern FIRE_RT_DATA void (*g_domShareGlobals)(void);   /* the program's: refShare on every global and static field */
#endif
FIRE_FN void ensureDomain(void) {
    Owned* c;
    if (g_domainOn) return;
    g_domainOn = true;
#ifdef FIRE_STR_CROSS
    if (g_domShareGlobals) g_domShareGlobals();
#endif
    if (g_domainRoot) for (c = g_domainRoot->head; c; c = c->next) markOwnedShared(c);
}
FIRE_FN bool sharedValue(Value v) {
    if (v.kind == K_Class) return leafAlive(v) && (FIRE_FLAGS_READ(&asObj(v)->h) & F_SHARED) != 0;   /* (a destroyed one: its memory may be gone - the access says so) */
    if (v.kind == K_Array && ownedOf(v)) return (FIRE_FLAGS_READ(&arrOf(v)->h) & F_SHARED) != 0;
    return false;
}

struct SectionReq { fire_atomic32 granted, done, refs; };   /* (granted/done: read by the other side while it waits) */
typedef struct JobReq { Value lam; Value* args; uint32_t n; OwnList* holder; struct ActorReply* reply; MsgFn fn; } JobReq;   /* (fn: a method call - args[0] is the object) */
typedef struct Req { SectionReq* sec; JobReq* job; } Req;
/* The requests of the threads (a ring queue). */
typedef struct ReqQueue { Req* items; uint32_t head, count, cap; } ReqQueue;
extern FIRE_RT_DATA ReqQueue g_reqs;
FIRE_FN void reqPush(Req r) {
    fire_mutex_lock(&g_reqM);
    if (g_reqs.count == g_reqs.cap) {
        uint32_t cap = g_reqs.cap ? g_reqs.cap * 2 : 8, i;
        Req* items = (Req*)fire_malloc(cap * sizeof(Req));
        if (!items) { fire_mutex_unlock(&g_reqM); allocFailed(); }
        for (i = 0; i < g_reqs.count; i++) items[i] = g_reqs.items[(g_reqs.head + i) % g_reqs.cap];
        free(g_reqs.items);
        g_reqs.items = items; g_reqs.head = 0; g_reqs.cap = cap;
    }
    g_reqs.items[(g_reqs.head + g_reqs.count) % g_reqs.cap] = r;
    g_reqs.count++;
    fire_mutex_unlock(&g_reqM);
}
/* Takes the oldest request (false: none). */
FIRE_FN bool reqPop(Req* r) {
    bool any;
    fire_mutex_lock(&g_reqM);
    any = g_reqs.count > 0;
    if (any) {
        *r = g_reqs.items[g_reqs.head];
        g_reqs.head = (g_reqs.head + 1) % g_reqs.cap;
        g_reqs.count--;
    }
    fire_mutex_unlock(&g_reqM);
    return any;
}
FIRE_FN uint32_t reqCount(void) {
    uint32_t n;
    fire_mutex_lock(&g_reqM);
    n = g_reqs.count;
    fire_mutex_unlock(&g_reqM);
    return n;
}

FIRE_FN bool fire_sectionGranted(void* ctx) { return fire_atomic_loadAcquire(&((SectionReq*)ctx)->granted) != 0; }
/* (... or the main program is away in a native: the thread takes the section itself - the request stays in the queue, the main program finds it done) */
#if defined(FIRE_VM) && !defined(FIRE_NO_GIL)
/* (the VM with the GIL lets go of it while its main program is in a native of a package that gets nothing of the shared domain: then a thread may take
 * its section itself, one at a time - native/vm/vm_pkg.c) */
FIRE_FN bool fire_vmGrantAway(SectionReq* r);
#endif
#ifdef FIRE_NO_GIL
/* Without the GIL a section of the globals is granted only while no other one runs (g_sectHeld, given back by sectionRelease) - whether the main program
 * grants it (drainQueue) or a thread takes it itself (fire_sectionGrantedAway): the others wait parked in blockUntil, like a task that waits for anything,
 * not at the lock of the globals. Without it every thread that asked while the main program served took its section at once and waited in domWriterEnter
 * - on the condition variable of the lock, with its system thread: a worker of the pool (or the main program's thread) that runs no task meanwhile and is
 * not counted as blocked. When the task in the section gave its worker away (the end of a time slice at a safe point inside the section, the main program
 * wanting its thread back), the workers were all waiting for it in domWriterEnter, none was left to run it: a deadlock (native/3510, 30 threads). */
FIRE_FN void sectFree(void);
FIRE_FN bool sectClaim(SectionReq* r) {
    if (fire_atomic_loadAcquire(&r->granted)) return true;
    if (lentLoadSC(&g_sectHeld) || !fire_domCas(&g_sectHeld, 0, 1)) return false;
    /* (the grant itself is a compare-and-swap: the main program and the thread may both claim the same request - the thread took it, ran its section and
     * gave the token back between the main program's look at `granted` and its claim of the token; the token would stay taken for a section that is over) */
    if (!fire_domCas(&r->granted, 0, 1)) sectFree();
    return true;
}
/* (the main program grants a request of the queue - unless its thread took it already) */
FIRE_FN bool fire_sectionGrantMain(void* ctx) {
    if (fire_atomic_loadAcquire(&((SectionReq*)ctx)->granted)) return true;
    if (!sectClaim((SectionReq*)ctx)) return false;
    notifyKey(ctx);
    return true;
}
/* (the section has ended: the next one may be granted - the oldest request that waits is woken when it may take it itself; else the main program grants
 * it at its next safe point, or a wait of the main program for the token looks again - notifyKey wakes the system threads. Only when a thread waits: the
 * queue holds the requests that the main program has not taken out yet - done ones too, thousands when a thread writes in a loop. Sequentially
 * consistent, both sides - the store here before the look at the waiters, a waiter's count before its look at the token (sectClaim): a thread that
 * counts itself after the look here finds the section free) */
FIRE_FN void sectFree(void) {
    SectionReq* next = NULL;
    uint32_t i;
    lentStoreSC(&g_sectHeld, 0);
    if (!lentLoadSC(&g_sectWaiters)) return;
    if (!fire_mainAway() && !fire_atomic_loadAcquire(&g_sectServing)) return;
    fire_mutex_lock(&g_reqM);
    for (i = 0; i < g_reqs.count && !next; i++) {
        SectionReq* q = g_reqs.items[(g_reqs.head + i) % g_reqs.cap].sec;
        if (q && !fire_atomic_loadAcquire(&q->granted)) next = q;
    }
    fire_mutex_unlock(&g_reqM);
    if (next) notifyKey(next);   /* (only the address as the key: the request may be gone by now - then nobody waits for it) */
}
#endif
FIRE_FN bool fire_sectionGrantedAway(void* ctx) {
    if (fire_sectionGranted(ctx)) return true;
#if defined(FIRE_VM) && !defined(FIRE_NO_GIL)
    if (!fire_vmGrantAway((SectionReq*)ctx)) return false;
#elif defined(FIRE_NO_GIL)
    if (!fire_mainAway() && !fire_atomic_loadAcquire(&g_sectServing)) return false;
    return sectClaim((SectionReq*)ctx);
#else
    if (!fire_mainAway()) return false;
#endif
    fire_atomic_storeRelease(&((SectionReq*)ctx)->granted, 1);
    return true;
}
FIRE_FN bool fire_sectionDone(void* ctx) { return fire_atomic_loadAcquire(&((SectionReq*)ctx)->done) != 0; }
/* One side lets go of the request (the last one frees it). */
FIRE_FN void sectionReqDrop(SectionReq* r) { if (fire_atomic_addAcqRel(&r->refs, (uint32_t)-1) == 1) free(r); }
FIRE_FN void sectionAcquire(void) {
    SectionReq* r = (SectionReq*)fire_malloc(sizeof(SectionReq));
    Req q;
    if (!r) allocFailed();
    fire_atomic_store(&r->granted, 0); fire_atomic_store(&r->done, 0); fire_atomic_store(&r->refs, 2);
    q.sec = r; q.job = NULL;
    reqPush(q);
    fire_atomic_or(&g_attn, ATTN_SECT);
    notifyEvent();
#ifdef FIRE_NO_GIL
    lentAddSC(&g_sectWaiters, 1);
    blockUntil(fire_sectionGrantedAway, r, false, 0);
    fire_atomic_add(&g_sectWaiters, (uint32_t)-1);
    domWriterEnter();
#else
    blockUntil(fire_sectionGrantedAway, r, false, 0);
#endif
    g_curSection = r;
}
FIRE_FN void sectionRelease(void) {
    SectionReq* r = g_curSection;
    g_curSection = NULL;
    if (!r) return;
#ifdef FIRE_NO_GIL
    domWriterLeave();
    fire_atomic_storeRelease(&r->done, 1);
    sectFree();   /* (before the notification: the main program that waits for the end grants the next one at once) */
#else
    fire_atomic_storeRelease(&r->done, 1);
#endif
    notifyKey(r);
    sectionReqDrop(r);
}
FIRE_FN void sectionAbort(void) { if (g_curSection) { g_secDepth = 0; sectionRelease(); } }
/* Waiting for something else (Sleep, a device, ...) inside a section: the thread gives its section back for the time of the wait - else the main program,
 * which grants sections only while it waits itself, would be held as long as the thread waits - and takes it again afterwards.
 *     int32_t held = sectionYieldBegin(); ...wait... sectionYieldEnd(held); */
FIRE_FN int32_t sectionYieldBegin(void) {
    int32_t held = 0;
    if (g_isThread && g_secDepth > 0) { held = g_secDepth; g_secDepth = 0; sectionRelease(); }
    return held;
}
FIRE_FN void sectionYieldEnd(int32_t held) { if (held > 0) { sectionAcquire(); g_secDepth = held; } }
#ifdef FIRE_NO_GIL
/* A fire thread as the owner of originals (without the GIL): `sync` from another thread into an original this thread owns (`taking` in this thread) is a
 * section of this thread - asked for here, granted at this thread's next safe point or wait (threadServe), which then waits until the sync is done, as the
 * main program does for its globals. When the thread ends its originals are destroyed first (`sync` says undefined), then what is still asked is granted. */
struct JobReq;
typedef struct ThreadRec {
    fire_mutex m; SectionReq** reqs; uint32_t n, cap; fire_atomic32 pending, refs; bool dead;
    struct JobReq** calls; uint32_t ncalls, capcalls; fire_atomic32 callsPending;   /* calls of lambdas bound to its objects (docs/ROADMAP_TASKS.md step 8 (e)) */
#ifdef FIRE_TASKS
    FireTask* task;   /* (a task: woken when something is asked of it - it may wait for something else) */
#endif
} ThreadRec;
extern FIRE_RT_DATA fire_atomic32 g_peerPending;   /* asked sections of all threads (ATTN_PEER is set while there are some) */
FIRE_FN void threadRecDrop(ThreadRec* r) {
    if (fire_atomic_addAcqRel(&r->refs, (uint32_t)-1) == 1) { free(r->reqs); free(r->calls); free(r); }
}
FIRE_FN void lamHomeRetain(void* box) { fire_atomic_add(&((ThreadRec*)box)->refs, 1); }
FIRE_FN void lamHomeDrop(void* box) { threadRecDrop((ThreadRec*)box); }
FIRE_FN void runJob(struct JobReq* j);
FIRE_FN void jobFail(struct JobReq* j);
/* The calls other threads sent for lambdas bound to this thread's objects (step 8 (e)): run at its safe points (the jump back of a loop) and while it waits;
 * once it has ended, they fail (its objects are gone). */
FIRE_FN void threadServeCalls(void) {
    ThreadRec* r = g_self;
    if (!r || !fire_atomic_load(&r->callsPending)) return;
    for (;;) {
        struct JobReq* j = NULL;
        bool dead;
        fire_mutex_lock(&r->m);
        if (r->ncalls) { j = r->calls[0]; memmove(r->calls, r->calls + 1, (r->ncalls - 1) * sizeof(struct JobReq*)); r->ncalls--; }
        if (!r->ncalls) fire_atomic_store(&r->callsPending, 0);
        dead = r->dead;
        fire_mutex_unlock(&r->m);
        if (!j) break;
        if (fire_atomic_add(&g_peerPending, (uint32_t)-1) == 1) {
            fire_atomic_and(&g_attn, ~(uint32_t)ATTN_PEER);
            if (fire_atomic_load(&g_peerPending)) fire_atomic_or(&g_attn, ATTN_PEER);
        }
        if (dead) jobFail(j); else runJob(j);
    }
}
/* Puts a call in for the thread `owner` (false: it has ended - the caller fails it). */
FIRE_FN bool threadRecPostCall(ThreadRec* owner, struct JobReq* j) {
    fire_mutex_lock(&owner->m);
    if (owner->dead) { fire_mutex_unlock(&owner->m); return false; }
    owner->calls = (struct JobReq**)fire_growPush(owner->calls, &owner->ncalls, &owner->capcalls, sizeof(struct JobReq*));
    owner->calls[owner->ncalls++] = j;
    fire_atomic_store(&owner->callsPending, 1);
#ifdef FIRE_TASKS
    if (owner->task) taskWake(owner->task);
#endif
    fire_mutex_unlock(&owner->m);
    fire_atomic_add(&g_peerPending, 1);
    fire_atomic_or(&g_attn, ATTN_PEER);
    notifyEvent();
    return true;
}
FIRE_FN void threadRecBegin(void) {
    ThreadRec* r = (ThreadRec*)fire_calloc(1, sizeof(ThreadRec));
    if (!r) allocFailed();
    fire_mutex_init(&r->m);
    fire_atomic_store(&r->refs, 1);
#ifdef FIRE_TASKS
    r->task = taskRunning() ? workerSelf()->cur : NULL;
#endif
    g_self = r;
    lentJoin();   /* (every fire strand announces epochs: it may read a buffer of the shared domain - see "Global buffers" at bufRetire) */
}
/* Grants what other threads asked of this one, one after the other (each: until its sync is done). */
FIRE_FN void threadServe(void) {
    ThreadRec* r = g_self;
    if (!r || !fire_atomic_load(&r->pending)) return;
    for (;;) {
        SectionReq* q = NULL;
        fire_mutex_lock(&r->m);
        if (r->n) { q = r->reqs[0]; memmove(r->reqs, r->reqs + 1, (r->n - 1) * sizeof(SectionReq*)); r->n--; }
        if (!r->n) fire_atomic_store(&r->pending, 0);
        fire_mutex_unlock(&r->m);
        if (!q) break;
        if (fire_atomic_add(&g_peerPending, (uint32_t)-1) == 1) {
            fire_atomic_and(&g_attn, ~(uint32_t)ATTN_PEER);
            if (fire_atomic_load(&g_peerPending)) fire_atomic_or(&g_attn, ATTN_PEER);
        }
        fire_atomic_storeRelease(&q->granted, 1);
        notifyKey(q);
        blockUntil(fire_sectionDone, q, false, 0);
        sectionReqDrop(q);
    }
}
/* The end of the thread (its scopes are destroyed): nothing more is asked of it; what was asked is granted (the originals are gone). */
FIRE_FN void threadRecEnd(void) {
    ThreadRec* r = g_self;
    lentLeave();
    if (!r) return;
    fire_mutex_lock(&r->m);
    r->dead = true;
#ifdef FIRE_TASKS
    r->task = NULL;
#endif
    fire_mutex_unlock(&r->m);
    threadServe();
    threadServeCalls();   /* (what is still there fails: the thread's objects are gone) */
    g_self = NULL;
    threadRecDrop(r);
}
/* Asks the owner of an original for its section (false: the owner has ended - nothing to wait for). */
FIRE_FN SectionReq* threadRecAsk(ThreadRec* owner) {
    SectionReq* q = (SectionReq*)fire_malloc(sizeof(SectionReq));
    if (!q) allocFailed();
    fire_atomic_store(&q->granted, 0); fire_atomic_store(&q->done, 0); fire_atomic_store(&q->refs, 2);
    fire_mutex_lock(&owner->m);
    if (owner->dead) { fire_mutex_unlock(&owner->m); free(q); return NULL; }
    owner->reqs = (SectionReq**)fire_growPush(owner->reqs, &owner->n, &owner->cap, sizeof(SectionReq*));
    owner->reqs[owner->n++] = q;
    fire_atomic_store(&owner->pending, 1);
#ifdef FIRE_TASKS
    if (owner->task) taskWake(owner->task);
#endif
    fire_mutex_unlock(&owner->m);
    fire_atomic_add(&g_peerPending, 1);
    fire_atomic_or(&g_attn, ATTN_PEER);
    notifyEvent();
    blockUntil(fire_sectionGranted, q, false, 0);
    return q;
}
#ifdef FIRE_TASKS
FIRE_FN bool blockUntilServing(bool (*pred)(void*), void* ctx, bool stopOnTerminate, int64_t deadlineMs);
/* ---- `await [ ... ]` side by side: every call but the last is a task of its own; the caller runs the last and then waits for the others. The calls get
 * the caller's objects lent (the caller waits): that is only safe when no two of them reach the same object - else they run one after the other. The
 * strings they reach may be counted by several at once: they count atomically from now on (R_SHARED). A task keeps its result and its exception in
 * arrays of its own (two tasks must not change the parts of one array at once); the caller moves them into res and fails when all are done. */
typedef struct AwaitItem {
    Value lam;
    Value res1, fails1;          /* (the arrays of one element the task writes) */
    OwnList scratch;             /* what the call leaves for its caller */
    OwnList global;              /* the global scope of the task: its exceptions */
    fire_atomic32 done;
    uint8_t left;                /* a `leave` in it */
    struct AwaitGroup* group;
    struct CancelNode* token;    /* the caller's token: an awaited call follows it */
} AwaitItem;
typedef struct AwaitGroup { fire_atomic32 pending; } AwaitGroup;
FIRE_FN bool fire_awaitDone(void* ctx) { return fire_atomic_loadAcquire(&((AwaitGroup*)ctx)->pending) == 0; }
/* (what a value reaches - objects, arrays, buffers into `seen`; false when one of them is in `others` already; the strings are shared) */
FIRE_FN bool awaitReach(Value root, CopyMap* seen, CopyMap* others) {
    Value* stack = NULL;
    uint32_t n = 0, cap = 0, i;
    bool ok = true;
    stack = (Value*)fire_growPush(stack, &n, &cap, sizeof(Value));
    stack[n++] = root;
    while (n && ok) {
        Value v = stack[--n];
        if (v.kind == K_String) { refShare(v); continue; }
        if (v.kind == K_Lambda) {
            Lam* l = lamOf(v);
            refShare(v);
            for (i = 0; i < l->ncaps; i++) { stack = (Value*)fire_growPush(stack, &n, &cap, sizeof(Value)); stack[n++] = lamCaps(l)[i]; }
            stack = (Value*)fire_growPush(stack, &n, &cap, sizeof(Value));
            stack[n++] = l->on;
            continue;
        }
        if (v.kind != K_Class && v.kind != K_Array && v.kind != K_Buffer) continue;
        if (!leafAlive(v)) continue;
        {
            Owned* h = leafOf(v);
            if (h->flags & F_SHARED) continue;   /* (the global scope: its lock holds it) */
            if (copyMapFind(others, h)) { ok = false; break; }
            if (copyMapFind(seen, h)) continue;
            copyMapPut(seen, h, Undef());
            if (v.kind == K_Class) {
                Obj* o = (Obj*)h;
                for (i = 0; i < o->nfields; i++) { stack = (Value*)fire_growPush(stack, &n, &cap, sizeof(Value)); stack[n++] = objFields(o)[i]; }
            } else if (v.kind == K_Array && arrValues((Arr*)h)) {
                Arr* a = (Arr*)h;
                for (i = 0; i < a->length; i++) { stack = (Value*)fire_growPush(stack, &n, &cap, sizeof(Value)); stack[n++] = arrItems(a)[i]; }
            }
        }
    }
    free(stack);
    return ok;
}
/* (the task of one call) */
FIRE_FN void awaitItemMain(void* p) {
    AwaitItem* it = (AwaitItem*)p;
    Value args[3];
    g_isThread = 1;
    g_domReader = 1;
    g_attnMask = ATTN_ALL | ATTN_PEER | ATTN_DOM;
    g_tick = 4096;
    threadRecBegin();
    if (fire_atomic_loadAcquire(&g_lentCount)) lentJoin();   /* (the caller may lend it a record that was lent to it) */
    g_globalOwn = &it->global;
    g_token = it->token;
    args[0] = it->res1; args[1] = it->fails1; args[2] = Int((int64_t)0);
    callLam(it->lam, 3, args, &it->scratch);
    if (g_unwind.active) { it->left = 1; clearUnwind(); }
    sectionAbort();
    threadRecEnd();
    strandRelease();
    free(g_pool.items);
    g_pool.items = NULL; g_pool.top = 0; g_pool.cap = 0;
    fire_strandDetach();
    {
        AwaitGroup* group = it->group;   /* (read before the count: at 0 the caller may free the items at once) */
        if (fire_atomic_addAcqRel(&group->pending, (uint32_t)-1) == 1) notifyKey(group);
    }
}
/* (moves the one element of `one` - and what it owns of it - to element i of `all`) */
FIRE_FN void awaitMove(Value one, Value all, uint32_t i, OwnList* fromGlobal) {
    Arr* a1 = arrOf(one);
    Arr* a = arrOf(all);
    Value v = arrItems(a1)[0];
    Owned* o = ownedOf(v);
    if (o && (o->owner == a1->parts || (fromGlobal && o->owner == fromGlobal))) {
        ownUnlink(o);
        if (o->okind == O_Object && fromGlobal) ownLink(g_globalOwn, o);   /* (an exception: it belongs to the global scope of the caller now) */
        else {
            if (!a->parts) a->parts = newPartsList(&a->h);
            ownLink(a->parts, o);
        }
    }
    retain(v);
    release(arrItems(a)[i]);
    arrItems(a)[i] = v;
}
/* True when the calls ran (side by side); false: they reach the same objects - the caller runs them one after the other. */
FIRE_FN bool awaitRunTasks(Value* lams, uint32_t n, Value res, Value fails, OwnList* list) {
    CopyMap all = {0};
    AwaitItem* items;
    AwaitGroup group;
    uint32_t i;
    bool left = false;
    if (res.kind != K_Array || fails.kind != K_Array || !ownedOf(res) || !ownedOf(fails)) return false;
    /* (the calls may use the main program's globals - not lent, read directly: from now on the global scope is shared, as at the first `fire` - the tasks read
     * it under the lock of the globals and change it in sections, which the waiting main program grants) */
    ensureDomain();
    for (i = 0; i < n; i++) {
        CopyMap mine = {0};
        uint32_t k;
        bool ok = lams[i].kind != K_Lambda || awaitReach(lams[i], &mine, &all);
        for (k = 0; ok && k < mine.cap; k++) if (mine.from[k]) copyMapPut(&all, mine.from[k], Undef());
        copyMapFree(&mine);
        if (!ok) { copyMapFree(&all); return false; }
    }
    copyMapFree(&all);
    items = (AwaitItem*)fire_calloc(n, sizeof(AwaitItem));
    if (!items) allocFailed();
    fire_atomic_store(&group.pending, n - 1);
    for (i = 0; i + 1 < n; i++) {
        AwaitItem* it = &items[i];
        it->lam = lams[i];
        it->group = &group;
        it->token = fire_curToken();
        cancelRetain(it->token);
        it->res1 = ArrV(allocArr(1, list));
        it->fails1 = ArrV(allocArr(1, list));
        ownListInit(&it->scratch, 0, NULL);
        ownListInit(&it->global, 0, NULL);
        taskSpawn(awaitItemMain, it, 0);
    }
    {
        /* (the last one here, on the caller's strand) */
        Value args[3];
        args[0] = res; args[1] = fails; args[2] = Int((int64_t)(n - 1));
        FIRE_TRACE_CUT(callLam(lams[n - 1], 3, args, list));
    }
    {
        /* (waiting for the others even when the last one left: they use the caller's objects) */
        UnwindState saved = g_unwind;
        if (saved.active) clearUnwind();
        if (g_isThread) blockUntil(fire_awaitDone, &group, false, 0);
        else blockUntilServing(fire_awaitDone, &group, false, 0);
        if (saved.active) g_unwind = saved;
    }
    for (i = 0; i + 1 < n; i++) {
        AwaitItem* it = &items[i];
        if (it->left) left = true;
        awaitMove(it->res1, res, i, NULL);
        awaitMove(it->fails1, fails, i, &it->global);
        destroyList(&it->scratch);
        destroyList(&it->global);   /* (what is left of its global scope) */
        cancelRelease(it->token);
    }
    free(items);
    if (left && !g_unwind.active) startLeave();
    return true;
}
#endif
FIRE_FN void threadRecDone(SectionReq* q) {
    if (!q) return;
    fire_atomic_storeRelease(&q->done, 1);
    notifyKey(q);
    sectionReqDrop(q);
}
#endif
/* One change of the shared domain from a thread: the section lasts from sectionScopeEnter to sectionScopeExit (with what Enter returned).
 * `sectionScopeEnterV` for a value: only an object or array of the shared domain needs one. */
FIRE_FN bool sectionScopeEnter(bool shared) {
    if (shared && g_isThread && g_secDepth == 0) { sectionAcquire(); g_secDepth = 1; return true; }
    return false;
}
FIRE_FN bool sectionScopeEnterV(Value v) {
    if (g_isThread && g_secDepth == 0 && g_domainOn && sharedValue(v)) { sectionAcquire(); g_secDepth = 1; return true; }
    return false;
}
FIRE_FN void sectionScopeExit(bool entered) { if (entered) { g_secDepth = 0; sectionRelease(); } }
/* `sync global { ... }`: in a thread the section starts here and ends at the matching exit (in the `finally` of the block); in the main program nothing. */
FIRE_FN void sectionEnterOp(void) { if (g_isThread && g_secDepth++ == 0) sectionAcquire(); }
FIRE_FN void sectionExitOp(void) { if (g_isThread && g_secDepth > 0 && --g_secDepth == 0) sectionRelease(); }

/* `fire global { ... } taking x`: the job (a lambda with the copies as parameters) is queued, the caller goes on. An argument that reaches an instance of a
 * `[NoCopy]` class is the ArgumentException before anything is copied or queued (no job runs). `fire on x` / `await on x` (onTarget): the first argument is the
 * object the block runs on, as it is - from a thread only one of the main program (its globals' domain) or an actor; `reply`: `await on` from a thread. */
FIRE_FN void jobFree(JobReq* j);
/* (the job itself: its lambda, the copies of its arguments; NULL - the exception is set - when it is refused) */
FIRE_FN JobReq* jobMakeEx(Value lam, const Value* args, uint32_t n, bool onTarget, ActorReply* reply, uint32_t asIs, OwnList* from);
FIRE_FN JobReq* jobMake(Value lam, const Value* args, uint32_t n, bool onTarget, ActorReply* reply) { return jobMakeEx(lam, args, n, onTarget, reply, 0, NULL); }
/* (`asIs`: the last arguments are `with` references - they go as they are, not copied; one that `from` owns - the end of a channel made for the job - goes to
 * the job's holder) */
FIRE_FN JobReq* jobMakeEx(Value lam, const Value* args, uint32_t n, bool onTarget, ActorReply* reply, uint32_t asIs, OwnList* from) {
    JobReq* j;
    uint32_t i;
    if (onTarget && n > 0 && g_isThread && args[0].kind == K_Class && leafAlive(args[0]) && !(leafOf(args[0])->flags & (F_SHARED | 8))) {
        fireError("ArgumentException", "'on': the object is not one of the main program (a thread may name a global variable of the main program)");
        return NULL;
    }
    for (i = onTarget ? 1 : 0; i + asIs < n; i++)
        if (args[i].kind == K_Class && !noCopyFree(args[i], "fire global")) return NULL;
    j = (JobReq*)fire_malloc(sizeof(JobReq));
    if (!j) allocFailed();
    j->lam = lam.kind == K_Lambda && lamOf(lam)->home ? lam : lamKeep(lam);   /* (a call at home: the lambda stays the caller's) */
    j->reply = reply;
    j->fn = NULL;
#ifdef FIRE_STR_CROSS
    /* (the lambda is made here and let go of by the main program, which runs it: it is counted atomically from now on, its captures too) */
    /* (a lambda is never immortal; the second call of the same lambda finds it shared already - its count may change on the main program meanwhile) */
    if (lam.kind == K_Lambda && !(lamOf(lam)->h.type & R_SHARED)) {
        Lam* l = lamOf(lam);
        uint32_t c;
        l->h.type |= R_SHARED;
        for (c = 0; c < l->ncaps; c++) if (isRef(lamCaps(l)[c]) && !(refOf(lamCaps(l)[c])->type & R_SHARED) && refOf(lamCaps(l)[c])->rc != IMMORTAL) refOf(lamCaps(l)[c])->type |= R_SHARED;
    }
#endif
    retain(lam);
    j->n = n;
    j->args = (Value*)fire_malloc((n ? n : 1) * sizeof(Value));
    j->holder = (OwnList*)fire_malloc(sizeof(OwnList));
    if (!j->args || !j->holder) allocFailed();
    ownListInit(j->holder, 0, NULL);
    for (i = 0; i < n; i++) {
        if (i + asIs >= n) {
            Owned* o = ownedOf(args[i]);
            j->args[i] = args[i];
            if (o && from && o->owner == from) { ownUnlink(o); ownLink(j->holder, o); }
            retain(args[i]);   /* (jobFree lets go of every argument) */
            continue;
        }
        if (onTarget && i == 0 && args[i].kind == K_Class) j->args[i] = args[i];   /* (the object itself) */
        else if (args[i].kind == K_Class) j->args[i] = deepCopyCross(args[i], j->holder);
        else { j->args[i] = strCross(args[i]); retain(j->args[i]); }
    }
    return j;
}
FIRE_FN void postJobEx(Value lam, const Value* args, uint32_t n, bool onTarget, ActorReply* reply) {
    Req q;
    JobReq* j = jobMake(lam, args, n, onTarget, reply);
    if (!j) return;
    q.sec = NULL; q.job = j;
    reqPush(q);
    fire_atomic_or(&g_attn, ATTN_SECT);
    notifyEvent();
}
FIRE_FN void postJob(Value lam, const Value* args, uint32_t n) { postJobEx(lam, args, n, false, NULL); }
/* `fire on x taking y with a, ch { ... }`: the last `asIs` arguments are `with` references (see jobMakeEx). */
FIRE_FN void postJobWith(Value lam, const Value* args, uint32_t n, bool onTarget, uint32_t asIs, OwnList* from) {
    Req q;
    JobReq* j = jobMakeEx(lam, args, n, onTarget, NULL, asIs, from);
    if (!j) return;
    q.sec = NULL; q.job = j;
    reqPush(q);
    fire_atomic_or(&g_attn, ATTN_SECT);
    notifyEvent();
}
/* `await on x { ... return v }`: the block runs in the main program's group with x itself and copies of the rest; the caller waits for its result (an
 * exception that the block does not catch is thrown here). The main program itself (or a member of its group) runs it at once. */
FIRE_FN Value awaitJobEx(Value lam, const Value* args, uint32_t n, bool onTarget, void* home);
FIRE_FN Value awaitOnJob(Value lam, const Value* args, uint32_t n) { return awaitJobEx(lam, args, n, true, NULL); }
#define FIRE_HOME_ENDED "The lambda is bound to an object of a fire thread that has ended: its target lives no more."
/* (a lambda bound to an actor, called elsewhere: the message that runs it - args[0] the lambda, args[1] the number of its arguments) */
FIRE_FN Value lamMsgRun(Value self, const Value* args, OwnList* list) { (void)self; return callLamV(args[0], (int)args[1].i, args + 2, list); }
/* The call of a lambda bound to an object of the main program, from a fire thread (docs/ROADMAP_TASKS.md step 8 (e)): a job of the main program - the
 * arguments are copied for it, the thread waits (and yields) until the result or the exception comes back. */
FIRE_FN Value lamCallAtHome(Value lam, int argc, const Value* args, OwnList* list) {
    Lam* l = lamOf(lam);
    if ((uint32_t)argc < l->nreq || (uint32_t)argc > l->nparams) {
        char text[120];
        snprintf(text, sizeof text, "Wrong number of arguments: expected %u, got %d.", (unsigned)l->nparams, argc);
        return fireError("ArgumentException", text);
    }
    if (l->home == 2 && l->on.kind == K_Class && leafAlive(l->on) && (leafOf(l->on)->flags & 8)) {
        /* an actor: a message its home runs at `process`; on its home itself the call runs at once */
        Mailbox* b = mailboxOf(asObj(l->on));
        Value av[18];
        int i;
        if (!b || b->home == fire_strandKey()) return callLamV(lam, argc, args, list);
        if (argc > 16) return fireError("ArgumentException", "A lambda bound to an actor takes at most 16 arguments when it is called from another thread.");
        av[0] = lam;
        av[1] = Int((int64_t)argc);
        for (i = 0; i < argc; i++) av[i + 2] = args[i].kind == K_Class ? copyValue(args[i], true, list) : args[i];
        return actorAwait(l->on, lamMsgRun, av, (uint32_t)argc + 2);
    }
    if (l->home == 2) {
#ifdef FIRE_NO_GIL
        if (!l->homeBox || l->homeBox == g_self) return callLamV(lam, argc, args, list);
        return awaitJobEx(lam, args, (uint32_t)argc, false, l->homeBox);
#else
        /* (with the GIL one thread runs at a time: the call may run here - unless its target is gone with its thread) */
        if (l->on.kind == K_Class && !leafAlive(l->on)) return fireError("ArgumentException", FIRE_HOME_ENDED);
        return callLamV(lam, argc, args, list);
#endif
    }
    return awaitJobEx(lam, args, (uint32_t)argc, false, NULL);
}
FIRE_FN Value awaitReplyOf(ActorReply* reply);
FIRE_FN ActorReply* replyNew(void) {
    ActorReply* reply = (ActorReply*)fire_malloc(sizeof(ActorReply));
    if (!reply) allocFailed();
    fire_atomic_store(&reply->done, 0);
    fire_atomic_store(&reply->claim, 0);
    reply->failed = 0;
    reply->result = Undef();
    ownListInit(&reply->travel, 0, NULL);
    return reply;
}
FIRE_FN Value awaitJobEx(Value lam, const Value* args, uint32_t n, bool onTarget, void* home) {
    ActorReply* reply;
    if (!g_isThread && !home) {
        OwnList scratch;
        Value copies[16];
        Value r;
        uint32_t i;
        if (n > 16) fatal("'await on' takes at most 15 values.");
        ownListInit(&scratch, poolMark(), NULL);
        for (i = 0; i < n; i++) copies[i] = i > 0 && args[i].kind == K_Class ? copyValue(args[i], true, &scratch) : args[i];
        r = callLam(lam, (int)n, copies, &scratch);
        transferOut(r, &scratch);   /* (a copy it gives back stays) */
        leave(&scratch);
        return r;
    }
    reply = replyNew();
#ifdef FIRE_NO_GIL
    if (home) {
        /* a fire thread: it runs the call at its safe points or while it waits */
        JobReq* j = jobMake(lam, args, n, false, reply);
        if (!j) { free(reply); return Undef(); }
        if (!threadRecPostCall((ThreadRec*)home, j)) { j->reply = NULL; jobFree(j); free(reply); return fireError("ArgumentException", FIRE_HOME_ENDED); }
    } else
#endif
    postJobEx(lam, args, n, onTarget, reply);
    if (g_unwind.active) { free(reply); return Undef(); }
    return awaitReplyOf(reply);
}
/* (the caller of a job waits for its reply - yielding the section it holds - and takes over its result or throws its exception) */
FIRE_FN Value awaitReplyOf(ActorReply* reply) {
    int32_t held;
    bool ok, failed;
    Value r;
    Owned* o;
    held = sectionYieldBegin();
    ok = fire_waitReply(reply);
    sectionYieldEnd(held);
    if (!ok) { fire_replyAbandon(reply); startLeave(); return Undef(); }   /* (terminate: the job may still run - it frees it then) */
    if (!fire_replyDone(reply)) { fire_replyAbandon(reply); fire_throwCancelled(cancelState(fire_curToken())); return Undef(); }   /* (cancelled: the same) */
    r = reply->result;
    failed = reply->failed != 0;
    if (reply->failed == 2) { destroyList(&reply->travel); free(reply); return fireError("ArgumentException", FIRE_HOME_ENDED); }
    o = ownedOf(r);
    if (o && o->owner == &reply->travel) ownUnlink(o);
    destroyList(&reply->travel);
    free(reply);
    if (failed && r.kind == K_Class) fire_traceAwaitedHere(asObj(r));   /* (where it is awaited: a section of its trace) */
    if (failed) return throwValueR(r, false);
    return r;
}

/* A job runs on the main program with the real globals; an exception that it does not catch ends the job and goes to `catch threads`. */
FIRE_FN Value jobUnhandled(Value exception) {
    /* (it belongs to nobody on its way - excTravel took it from its scope - and waits in the queue of `catch threads`; what it holds goes with it: strings as
     * copies for the main program when the job runs on another thread - `fire on` an object of a thread -, the objects it owns travel, a reference to an object
     * of the job that the exception does not own is dead after the job's scopes went) */
    { Owned* eo = ownedOf(exception); if (eo) replyCrossTree(eo); }
    exitExcAdd(&g_jobExc, exception);   /* (it waits here until the scopes of the job are gone - runJob hands it on) */
    unwindTo(UW_LEAVE, NULL, Undef(), 0);
    return Undef();
}
FIRE_FN void jobFree(JobReq* j) {
    uint32_t i;
    for (i = 0; i < j->n; i++) release(j->args[i]);
    destroyList(j->holder);
    free(j->holder);
    free(j->args);
    release(j->lam);
    free(j);
}
FIRE_FN void runJob(JobReq* j) {
    Handler* savedHandlers = g_handlers;
    OwnList scratch;
    uint32_t i;
    g_handlers = NULL;   /* what the main program has registered does not see the job's exceptions */
    g_jobDepth++;
    ownListInit(&scratch, poolMark(), NULL);
    if (j->reply) {
        /* `await on`: the result or the exception goes back to the thread that waits */
        ActorReply* rp = j->reply;
        Value r;
#ifdef FIRE_EXCEPTIONS
        ReplyCatch c;
        c.caught = 0;
        c.exc = Undef();
        c.h.info = &fire_replyCatchInfo;
        c.h.fn = fire_replyCatch;
        c.h.ctx = &c;
        pushHandler(&c.h);
#endif
        if (j->fn) {
            /* (a method of the globals: what came moved travels in the argument list of the call, as from a caller here - the callee keeps what it takes) */
            j->holder->parent = &scratch;
            j->holder->mark = AL_MARK;
            g_argIn = j->holder;
            r = j->fn(j->args[0], j->args + 1, &scratch);
            g_argIn = NULL;
        } else r = callLam(j->lam, (int)j->n, j->args, &scratch);
#ifdef FIRE_EXCEPTIONS
        if (g_handlers == &c.h) popHandler();
        if (c.caught) {
            Owned* e;
            if (g_unwind.active && g_unwind.kind == UW_JUMP && g_unwind.target == &c.h) clearUnwind();
            e = ownedOf(c.exc);
            if (e) { if (e->owner) ownUnlink(e); ownLink(&rp->travel, e); replyCrossTree(e); }
            rp->result = c.exc;
            rp->failed = 1;
        } else
#endif
        if (!g_unwind.active) rp->result = replyResult(r, j->holder, &rp->travel, &scratch);
        adopt(r, &scratch);
        fire_replyFinish(rp);
    } else callLam(j->lam, (int)j->n, j->args, &scratch);
    if (g_unwind.active) clearUnwind();
    g_jobDepth--;
    g_handlers = savedHandlers;
    leave(&scratch);
    (void)i;
    jobFree(j);
    exitExcFlush(&g_jobExc);   /* (the exception that ended the job: now it goes to the main program) */
}
/* A call that cannot run any more (the thread of its target has ended): the caller fails it (failed 2). */
FIRE_FN void jobFail(JobReq* j) {
    if (j->reply) { j->reply->result = Undef(); j->reply->failed = 2; fire_replyFinish(j->reply); }
    jobFree(j);
}

/* The main program serves the queue: each section is granted in turn (it waits until it ends), each job runs. Returns how many entries it handled.
 * Without the GIL the main program lets go of the globals for the sections it serves - once, not for each - and meanwhile (g_sectServing) a
 * thread that asks for the next section takes it itself (fire_sectionGrantedAway) and reads the globals without waiting for the main program's next safe
 * point. A thread that writes a global in a loop paid four or five sleeps and wake-ups of the kernel per write (the read side at the main program's tick,
 * its grant, the main program letting go, the end), ~50 us; now about one. Not longer than FIRE_DRAIN_MS: then the main program goes on (and serves the
 * rest at its next safe point). */
#ifdef FIRE_NO_GIL
/* (not fire_awayBegin: away, a thread's call of a method of an object of the globals would run in the thread instead of as a job of the main program -
 * only the sections are taken; the threads that wait for one already look again) */
FIRE_FN void sectServingSet(uint32_t on) {
    fire_atomic_storeRelease(&g_sectServing, on);
    if (on && (fire_atomic_load(&g_attn) & ATTN_SECT)) notifyEventAll();
}
#endif
#ifndef FIRE_DRAIN_MS
#define FIRE_DRAIN_MS 2
#endif
FIRE_FN int drainQueue(void) {
    int handled = 0;
    Req r;
#ifdef FIRE_NO_GIL
    bool out = false;
    int64_t until = 0;
#endif
    while (reqPop(&r)) {
        handled++;
        if (r.sec) {
            SectionReq* sec = r.sec;
#ifdef FIRE_NO_GIL
            /* (out of the globals for the sections: the main program only waits here - unless it is away in a native already, or serves for a thread) */
            if (!out && !g_isThread && g_awayDepth == 0) { strandRelease(); g_mainOut = 1; sectServingSet(1); out = true; until = steadyMs() + FIRE_DRAIN_MS; }
#endif
#ifdef FIRE_NO_GIL
            blockUntil(fire_sectionGrantMain, sec, false, 0);   /* (one at a time: after the one that runs - sectClaim) */
#else
            fire_atomic_storeRelease(&sec->granted, 1);
            notifyKey(sec);
#endif
            blockUntil(fire_sectionDone, sec, false, 0);
            sectionReqDrop(sec);
#ifdef FIRE_NO_GIL
            if (out && steadyMs() >= until) { g_drainRest = steadyMs() + FIRE_DRAIN_MS; break; }   /* (the main program's turn: the rest after it) */
#endif
        } else {
#ifdef FIRE_NO_GIL
            if (out) { sectServingSet(0); g_mainOut = 0; strandAcquire(); out = false; }   /* (a job is fire code of the main program: in the globals again) */
#endif
            runJob(r.job);
        }
    }
#ifdef FIRE_NO_GIL
    if (out) { sectServingSet(0); g_mainOut = 0; strandAcquire(); }
#endif
    fire_atomic_and(&g_attn, ~(uint32_t)ATTN_SECT);
    /* (asked after the last look, or left for the next safe point: the flag again - a thread that pushed its request between the look and the clearing set
     * it before the clearing, and would wait for a grant nobody looks for) */
    if (reqCount() > 0) fire_atomic_or(&g_attn, ATTN_SECT);
    return handled;
}

/* The copies that `taking` made remember their original (flag 32 on the copy, 4 on the original), for `sync`. A destroyed original is recorded as null: `sync`
 * then says `undefined`. */
extern FIRE_RT_DATA PtrMap g_originOf;   /* copy -> original (null: destroyed) */
extern FIRE_RT_DATA PtrMap g_copiesOf;   /* original -> PtrVec* of its copies */
extern FIRE_RT_DATA fire_mutex g_originM;  /* (both maps: a thread makes copies for its own threads, another syncs or destroys at the same time) */
#ifdef FIRE_NO_GIL
extern FIRE_RT_DATA PtrMap g_originOwner;   /* copy -> ThreadRec* of the fire thread that owns its original (none: the main program's) */
#endif
FIRE_FN void originAdd(Obj* copy, Obj* original) {
    void** slot;
    PtrVec* copies;
    copy->h.flags |= 32;
    original->h.flags |= 4;
    fire_mutex_lock(&g_originM);
    ptrMapPut(&g_originOf, copy, original);
#ifdef FIRE_NO_GIL
    if (g_isThread && g_self) { fire_atomic_add(&g_self->refs, 1); ptrMapPut(&g_originOwner, copy, g_self); }
#endif
    slot = ptrMapFind(&g_copiesOf, original);
    if (slot) copies = (PtrVec*)*slot;
    else {
        copies = (PtrVec*)fire_calloc(1, sizeof(PtrVec));
        if (!copies) allocFailed();
        ptrMapPut(&g_copiesOf, original, copies);
    }
    ptrVecPush(copies, copy);
    fire_mutex_unlock(&g_originM);
}
FIRE_FN void originFree(Obj* o) {
    uint32_t i;
    if (o->h.flags & 8) actorFree(o);
    if (!(o->h.flags & (32 | 4))) return;
    fire_mutex_lock(&g_originM);
    if (o->h.flags & 32) {
        void** slot = ptrMapFind(&g_originOf, o);
        if (slot) {
            Obj* target = (Obj*)*slot;
            if (target) {
                void** cs = ptrMapFind(&g_copiesOf, target);
                if (cs) {
                    PtrVec* copies = (PtrVec*)*cs;
                    for (i = 0; i < copies->count; i++)
                        if (copies->items[i] == o) { copies->items[i] = copies->items[--copies->count]; break; }
                }
            }
            ptrMapRemove(&g_originOf, o);
        }
#ifdef FIRE_NO_GIL
        {
            void** ow = ptrMapFind(&g_originOwner, o);
            if (ow) { threadRecDrop((ThreadRec*)*ow); ptrMapRemove(&g_originOwner, o); }
        }
#endif
    }
    if (o->h.flags & 4) {
        void** cs = ptrMapFind(&g_copiesOf, o);
        if (cs) {
            PtrVec* copies = (PtrVec*)*cs;
            for (i = 0; i < copies->count; i++) ptrMapPut(&g_originOf, copies->items[i], NULL);
            free(copies->items);
            free(copies);
            ptrMapRemove(&g_copiesOf, o);
        }
    }
    fire_mutex_unlock(&g_originM);
}

/* `fire ... taking x`: what the thread gets. An object, array or buffer is copied with everything reachable from it, whoever owns the parts (isolated,
 * THREADING_DESIGN 3); a copied object owned by another copied one belongs to its copy, every other copy to `travel` (the root scope of the thread). A string
 * or lambda is shared (the thread gets a count of it), other values are plain. */
/* A lambda for another thread (`taking`, a field of what a thread takes; docs/ROADMAP_TASKS.md step 8 (e)): a copy with a store of its own - its captures copied for
 * the thread like the rest of what it gets; its target stays, and its calls run where the target lives (home: the main program when the main program sends
 * it, else another fire thread). `rc`: its first count (1: the place that receives it; 0: a field, which counts it itself). A destroyed one stays as it is. */
FIRE_FN Value takeCopy(Value v, OwnList* travel);
/* Where the calls of `l` run once it leaves this thread (the copy of `from`): where `from`'s ran, or - bound to an object - where the object lives: an actor
 * (its mailbox), an object of this fire thread (its ThreadRec), an object of the main program. */
FIRE_FN void lamSetHome(Lam* l, const Lam* from) {
    void* box = NULL;
    uint32_t home;
    if (from->home) { home = from->home; box = from->homeBox; }
    else if (from->on.kind != K_Class || !leafAlive(from->on)) home = 0;
    else if (leafOf(from->on)->flags & 8) home = 2;   /* (an actor) */
    else if (g_isThread && !(leafOf(from->on)->flags & F_SHARED)) {
        home = 2;
#ifdef FIRE_NO_GIL
        box = g_self;
#endif
    } else home = 1;
    FIRE_LAM_HOME_RETAIN(box);
    if (l->homeBox && l->homeBox != box) FIRE_LAM_HOME_DROP(l->homeBox);
    else if (l->homeBox == box) { FIRE_LAM_HOME_DROP(box); }   /* (the same: it was counted already) */
    l->home = home;
    l->homeBox = box;
}
FIRE_FN Value lamTakeCopy(Value v, OwnList* travel, uint32_t rc) {
    Lam* a = lamOf(v);
    Lam* l;
    uint32_t i;
    if (a->o.flags & 1) { if (rc) retain(v); return v; }
    l = allocLamBare(a->nparams, a->ncaps, a->fn);
    l->h.rc = rc;
    l->nreq = a->nreq;
    l->dflt = a->dflt;
    l->targs = a->targs;
    l->origin = a->origin;
    l->ptypes = a->ptypes;
    l->psigs = a->psigs;
#ifdef FIRE_REFLECTION
    l->sel = a->sel;
    l->nsel = a->nsel;
#endif
    l->on = a->on;
    lamSetHome(l, a);
    if (travel) ownLink(travel, &l->o);
    for (i = 0; i < a->ncaps; i++) {
        Value c = takeCopy(lamCaps(a)[i], &l->store);   /* (a string or a lambda comes with its count, an object or an array belongs to the store) */
        if (c.kind != K_String && c.kind != K_Lambda) retain(c);
        lamCaps(l)[i] = c;
    }
    return LamV(l);
}
FIRE_FN Value takeCopy(Value v, OwnList* travel) {
    DeepCopier c;
    Value copy;
    switch (v.kind) {
        case K_Class:
            copierInit(&c, travel);
            c.taking = true;
            c.cross = true;
            copy = copierRun(&c, v);
            copierFree(&c);
            originAdd(asObj(copy), asObj(v));
            return copy;
        case K_Array: case K_Buffer:
            if (!ownedOf(v)) return v;
            copierInit(&c, travel);
            c.taking = true;
            c.cross = true;
            copy = copierRun(&c, v);
            copierFree(&c);
            return copy;
        case K_String: v = strCross(v); retain(v); return v;
        case K_Lambda: return lamTakeCopy(v, travel, 1);
        default: return v;
    }
}

/* `fire ... taking a taking b`: every `taking` is a copy, so an instance of a `[NoCopy]` class reachable from one of them is the ArgumentException - checked
 * for all of them before the first is copied (the thread does not start). */
FIRE_FN bool takingNoCopyFree(const Value* vs, uint32_t n) {
    uint32_t i;
    for (i = 0; i < n; i++) if (!noCopyFree(vs[i], "taking")) return false;
    return true;
}

/* ---- `fire handover x`: x goes to the thread without a copy (the VM: Runtime.ObjectHandover). Everything reachable from x through fields and elements, and
 * what the objects (and arrays) own, moves as it is: a part whose owner moves too keeps it, every other part belongs to `travel` (the root scope of the thread)
 * from then on, whoever owned it before; the parts leave the shared domain of the globals. Actors and destroyed values stay shared references. */
FIRE_FN Value ownedValue(Owned* h) { return h->okind == O_Object ? ObjV((Obj*)h) : h->okind == O_Array ? ArrV((Arr*)h) : h->okind == O_Lambda ? LamV(lamOfOwned(h)) : BufV((Buf*)h); }
FIRE_COLD FIRE_FN Value handoverRefused(const char* what) {
    char text[200];
    snprintf(text, sizeof text, "'handover' rejected: %s", what);
    return fireError("ArgumentException", text);
}
/* The parts that move (`seen` marks them, `parts` lists them in discovery order); false - the ArgumentException is thrown - for a lambda or a pointer in a field
 * or an element, and in a fire thread for a part of the main program's globals (the thread does not own it). Nothing is changed. */
FIRE_FN bool handoverDiscover(Value v, CopyMap* seen, Owned*** parts, uint32_t* count, uint32_t* cap) {
    Value* pending = NULL;
    uint32_t pn = 0, pcap = 0, i;
    bool ok = true;
    if (!ownedOf(v)) return true;
    pending = (Value*)fire_growPush(pending, &pn, &pcap, sizeof(Value));
    pending[pn++] = v;
    while (pn) {
        Value x = pending[--pn];
        Owned* h;
        Owned* k;
        if (isPtr(x)) {
            handoverRefused("raw pointers cannot be handed to a thread.");
            ok = false;
            break;
        }
        h = ownedOf(x);
        if (!h || copyMapFind(seen, h)) continue;
        if (h->okind == O_Object && (h->flags & 8)) continue;   /* an actor stays a shared reference */
        if (g_isThread && (h->flags & F_SHARED)) {
            handoverRefused("it reaches an object of the main program's global variables, which this thread does not own.");
            ok = false;
            break;
        }
        copyMapPut(seen, h, Undef());
        *parts = (Owned**)fire_growPush(*parts, count, cap, sizeof(Owned*));
        (*parts)[(*count)++] = h;
        if (h->okind == O_Object) {
            Obj* o = (Obj*)h;
            for (i = 0; i < o->nfields; i++) {
                pending = (Value*)fire_growPush(pending, &pn, &pcap, sizeof(Value));
                pending[pn++] = objFields(o)[i];
            }
            for (k = objOwnedHead(o); k; k = k->next) {
                pending = (Value*)fire_growPush(pending, &pn, &pcap, sizeof(Value));
                pending[pn++] = ownedValue(k);
            }
        } else if (h->okind == O_Lambda) {   /* (it moves with its store: what it captured goes along) */
            Lam* l = lamOfOwned(h);
            for (i = 0; i < l->ncaps; i++) {
                pending = (Value*)fire_growPush(pending, &pn, &pcap, sizeof(Value));
                pending[pn++] = lamCaps(l)[i];
            }
            for (k = l->store.head; k; k = k->next) {
                pending = (Value*)fire_growPush(pending, &pn, &pcap, sizeof(Value));
                pending[pn++] = ownedValue(k);
            }
        } else if (h->okind == O_Array) {
            Arr* a = (Arr*)h;
            Value* items = arrValues(a);   /* (a packed array holds numbers only: it is not unpacked - its move costs nothing per element) */
            for (i = 0; items && i < a->length; i++) {
                pending = (Value*)fire_growPush(pending, &pn, &pcap, sizeof(Value));
                pending[pn++] = items[i];
            }
            for (k = a->parts ? a->parts->head : NULL; k; k = k->next) {
                pending = (Value*)fire_growPush(pending, &pn, &pcap, sizeof(Value));
                pending[pn++] = ownedValue(k);
            }
        }
    }
    free(pending);
    return ok;
}
/* The check before anything is copied or moved (for all `handover` values of a `fire`). */
FIRE_FN bool handoverFree(const Value* vs, uint32_t n) {
    uint32_t i;
    for (i = 0; i < n; i++) {
        CopyMap seen = {0};
        Owned** parts = NULL;
        uint32_t count = 0, cap = 0;
        bool ok = handoverDiscover(vs[i], &seen, &parts, &count, &cap);
        copyMapFree(&seen);
        free(parts);
        if (!ok) return false;
    }
    return true;
}
#ifndef FIRE_UNCHECKED
/* (a reference to a moved part: the next generation - the one the part gets) */
FIRE_FN void handoverRehome(Value* v, CopyMap* seen) {
    if ((v->kind == K_Class || v->kind == K_Array || v->kind == K_Buffer) && leafAlive(*v) && copyMapFind(seen, leafOf(*v)))
        FIRE_SETGEN(*v, (FIRE_VGEN(*v) + 1) & FIRE_GEN_MASK);
}
#endif
FIRE_FN void handOverAll(const Value* vs, Value* out, uint32_t n, OwnList* travel);
/* `handover x` in a lambda: x and what it reaches move - like a handover to a thread, every reference from before is dead (the caller's variable is reset by
 * the generated code). They go to the statement temporaries `temps`, from where the new lambda takes them into its store (lamOwnStore). */
FIRE_FN Value fire_lambdaHandover(Value v, OwnList* temps) {
    Value out = v;
    Owned* o = ownedOf(v);
    if (!o) return v;
    if (v.kind == K_Lambda) { if (o->owner) ownUnlink(o); ownLink(temps, o); return v; }   /* (a lambda moves as it is) */
    if (!handoverFree(&v, 1)) return Undef();   /* (refused: the exception is set) */
    handOverAll(&v, &out, 1, temps);
    return out;
}
/* What the thread gets for the `handover` values `vs` of one `fire` (all together: one may reach another): each value itself, moved (see above); a string or
 * lambda is shared as with `taking`. Every moved part gets the next generation of its slot - the references among the parts and the values the thread gets
 * carry it, every other Value (the sender's, from before the handover) is dead from then on: its use is the DestroyedException "... was handed over to a
 * thread" (destroyedError, handedOverRef), as in the VM (Runtime.ObjectHandover.MoveAll). An original with `taking` copies counts as gone for their `sync`. */
FIRE_FN void handOverAllEx(const Value* vs, Value* out, uint32_t n, OwnList* travel, bool retire);
FIRE_FN void handOverAll(const Value* vs, Value* out, uint32_t n, OwnList* travel) { handOverAllEx(vs, out, n, travel, true); }
/* (retire false: the parts keep their identity - a record that moves: nobody can change it, so the other references stay valid; step 9) */
FIRE_FN void handOverAllEx(const Value* vs, Value* out, uint32_t n, OwnList* travel, bool retire) {
    CopyMap seen = {0};
    Owned** parts = NULL;
    uint32_t count = 0, cap = 0, i;
    for (i = 0; i < n; i++) {
        out[i] = vs[i];
        if (vs[i].kind == K_String) { out[i] = strCross(vs[i]); retain(out[i]); }
        else {
            if (vs[i].kind == K_Lambda) retain(vs[i]);   /* (the thread's count; the lambda itself moves like a part) */
            handoverDiscover(vs[i], &seen, &parts, &count, &cap);
        }   /* (checked before: handoverFree) */
    }
    for (i = 0; i < count; i++) {
        Owned* h = parts[i];
        OwnList* l = h->owner;
        if (!(l && l->holder && copyMapFind(&seen, l->holder))) {
            if (l) ownUnlink(h);
            ownLink(travel, h);
        }
    }
    for (i = 0; i < count; i++) parts[i]->flags &= (uint8_t)~F_SHARED;
    /* a bound lambda whose target does not move with it: its calls run where the target lives */
    for (i = 0; i < count; i++)
        if (parts[i]->okind == O_Lambda) {
            Lam* l = lamOfOwned(parts[i]);
            if (!l->home && l->on.kind == K_Class && leafAlive(l->on) && !copyMapFind(&seen, leafOf(l->on))) lamSetHome(l, l);
        }
#ifdef FIRE_STR_CROSS
    /* (the strings in the moved parts: the sender may hold them too - the thread gets copies) */
    for (i = 0; i < count; i++) {
        uint32_t k;
        if (parts[i]->okind == O_Object) { Obj* o = (Obj*)parts[i]; for (k = 0; k < o->nfields; k++) strCrossAt(&objFields(o)[k]); }
        else if (parts[i]->okind == O_Lambda) { Lam* l = lamOfOwned(parts[i]); for (k = 0; k < l->ncaps; k++) strCrossAt(&lamCaps(l)[k]); }
        else if (parts[i]->okind == O_Array && arrValues((Arr*)parts[i])) { Arr* a = (Arr*)parts[i]; for (k = 0; k < a->length; k++) strCrossAt(&arrItems(a)[k]); }
    }
#endif
    if (retire) lentHandedOn(parts, count);
#ifndef FIRE_UNCHECKED
    if (retire) for (i = 0; i < count; i++) {
        Owned* h = parts[i];
        uint32_t k;
        if (h->okind == O_Object) {
            Obj* o = (Obj*)h;
            for (k = 0; k < o->nfields; k++) handoverRehome(&objFields(o)[k], &seen);
            if (h->flags & 4) {   /* an original with `taking` copies: for them it is gone (`sync` says undefined), as in the VM */
                void** cs;
                fire_mutex_lock(&g_originM);
                cs = ptrMapFind(&g_copiesOf, o);
                if (cs) {
                    PtrVec* copies = (PtrVec*)*cs;
                    for (k = 0; k < copies->count; k++) ptrMapPut(&g_originOf, copies->items[k], NULL);
                    free(copies->items);
                    free(copies);
                    ptrMapRemove(&g_copiesOf, o);
                }
                fire_mutex_unlock(&g_originM);
                h->flags &= (uint8_t)~4;
            }
        } else if (h->okind == O_Array) {
            Arr* a = (Arr*)h;
            Value* items = arrValues(a);
            for (k = 0; items && k < a->length; k++) handoverRehome(&items[k], &seen);
        } else if (h->okind == O_Lambda) {
            Lam* l = lamOfOwned(h);
            for (k = 0; k < l->ncaps; k++) handoverRehome(&lamCaps(l)[k], &seen);
        }
    }
    if (retire) for (i = 0; i < n; i++) handoverRehome(&out[i], &seen);
    if (retire) for (i = 0; i < count; i++) {
        if (parts[i]->okind != O_Lambda) slotBump(parts[i]);   /* (a lambda has no slot: its memory is counted) */
    }
#endif
    copyMapFree(&seen);
    free(parts);
}

/* ---- Rule 10 (docs/ROADMAP_TASKS.md step 8): what a fire thread writes into the main program's globals (a global variable or static field, a field or an
 * element of one of their objects or arrays) and the arguments of a method of one of their objects (which runs as a job of the main program) go there: a
 * value as it is; an object (array, buffer, lambda) of the thread only when it is fresh (`new`, a call's result, `copy x`) or taken (`take x`) - it moves
 * like `handover` (every reference from before is dead) and joins the globals' domain. Another one of the thread is the ArgumentException; one of the main
 * program, an actor and a destroyed one stay the references they are (as in the VM: VM.ToMainGlobals, CallGlobalsMethodAtHome). */
FIRE_FN void noteGlobalTake(Value v) { if (g_isThread) g_pendingTake = ownedOf(v); }
FIRE_FN void noteGlobalClaim(Value v, OwnList* temps) {
    Owned* o;
    if (g_isThread && (o = ownedOf(v)) != NULL && scopeListOf(o) == temps) g_pendingTake = o;
}
FIRE_FN void noteHolderClaim(Value holder, Value v, OwnList* temps) { if (g_isThread && sharedValue(holder)) noteGlobalClaim(v, temps); }
FIRE_COLD FIRE_FN bool mainNeedsWord(const char* what, const char* method) {
    char text[320];
    if (method) snprintf(text, sizeof text, "'%s' runs in the main program (an object of its globals): an object of this thread goes there only with a word - 'copy x' (a copy) or 'take x' (moved).", method);
    else snprintf(text, sizeof text, "%s belongs to the main program: an object of this thread goes there only with a word - 'copy x' (a copy) or 'take x' (moved).", what);
    fireError("ArgumentException", text);
    return false;
}
/* (0: it goes as it is, 1: it moves, 2: it needs a word) */
FIRE_FN int mainGlobalsKind(Value v, bool fresh) {
    Owned* o;
    if (v.kind != K_Class && v.kind != K_Array && v.kind != K_Buffer && v.kind != K_Lambda) return 0;
    if (v.kind != K_Lambda && !leafAlive(v)) return 0;
    o = ownedOf(v);
    if (!o || (o->flags & F_SHARED)) return 0;
    if (o->okind == O_Object && (o->flags & 8)) return 0;   /* (an actor) */
    if (o->owner && (o->owner == g_domainRoot || (o->owner->holder && (o->owner->holder->flags & F_SHARED)))) return 0;   /* (a lambda of the globals carries no flag) */
    return fresh || o == (const Owned*)g_pendingTake ? 1 : 2;
}
/* (it moves to `target`; false - the exception is set - when it cannot: a raw pointer in it) */
FIRE_FN bool moveToMain(Value* v, OwnList* target, bool share) {
    Owned* o = ownedOf(*v);
    Value out = *v;
    if (v->kind == K_Lambda) {
        if (o->owner) ownUnlink(o);
        ownLink(target, o);
    } else {
        if (!handoverFree(v, 1)) return false;
        handOverAll(v, &out, 1, target);
        *v = out;
    }
    if (share) { refShare(*v); markOwnedShared(o); }
    return true;
}
/* A store into a global variable, a static field (target NULL: the main program's global scope) or a field or an element of `holder`. */
FIRE_FN bool toMainGlobals(Value* v, OwnList* target, const char* what) {
    int k = mainGlobalsKind(*v, false);
    g_pendingTake = NULL;
    if (k == 0) return true;
    if (k == 2) return mainNeedsWord(what, NULL);
    return moveToMain(v, target ? target : g_domainRoot, true);
}
FIRE_FN bool toMainHolder(Value holder, Value* v, const char* what) {
    Owned* h = ownedOf(holder);
    OwnList* target;
    if (!h || h->okind == O_Buffer || h->okind == O_Lambda) { g_pendingTake = NULL; return true; }
    if (h->okind == O_Object) target = objOwned((Obj*)h);
    else {
        Arr* a = (Arr*)h;
        if (!a->parts) a->parts = newPartsList(&a->h);
        target = a->parts;
    }
    return toMainGlobals(v, target, what);
}
/* `x.TakeGlobal()` in a fire thread: x goes to the global scope of the main program (in a section - the main program is held) and into the globals' domain;
 * it keeps its identity - the thread's references stay valid and reach it as an object of the globals (rule 10). */
/* (a lambda of what moved whose calls were to come to this thread - bound to what is the main program's now: its calls go there) */
FIRE_FN void takeGlobalRehome(Owned* o, int depth) {
    Owned* k;
    if (depth > 10000) return;
    if (o->okind == O_Lambda) {
        Lam* l = lamOfOwned(o);
        if (l->home == 2 && l->on.kind == K_Class && leafAlive(l->on) && (leafOf(l->on)->flags & F_SHARED) && !(leafOf(l->on)->flags & 8)) {
            if (l->homeBox) FIRE_LAM_HOME_DROP(l->homeBox);
            l->home = 1;
            l->homeBox = NULL;
        }
        for (k = l->store.head; k; k = k->next) takeGlobalRehome(k, depth + 1);
    } else if (o->okind == O_Object) {
        for (k = objOwnedHead((Obj*)o); k; k = k->next) takeGlobalRehome(k, depth + 1);
    } else if (o->okind == O_Array && ((Arr*)o)->parts) {
        for (k = ((Arr*)o)->parts->head; k; k = k->next) takeGlobalRehome(k, depth + 1);
    }
}
/* Before `x.TakeGlobal()` in a fire thread: what x and the things it owns point to must be in what moves, the main program's already (its globals, an actor)
 * or a value - else the main program would reach an object of this thread through a field: the ArgumentException (false), nothing moves. */
FIRE_FN bool takeGlobalSafeRef(Owned* root, Value v) {
    Owned* h = ownedOf(v);
    if (!h || (h->flags & (1 | F_SHARED))) return true;
    if (h->okind == O_Object && (h->flags & 8)) return true;   /* (an actor) */
    if (h->okind != O_Lambda && !leafAlive(v)) return true;
    if (h->owner && (h->owner == g_domainRoot || (h->owner->holder && (h->owner->holder->flags & F_SHARED)))) return true;
    return ownsTransitively(root, h);
}
FIRE_FN bool takeGlobalSafeNode(Owned* root, Owned* node, int depth) {
    Owned* k;
    uint32_t i;
    if (depth > 10000) return true;
    if (node->okind == O_Object) {
        Obj* x = (Obj*)node;
        for (i = 0; i < x->nfields; i++) if (!takeGlobalSafeRef(root, objFields(x)[i])) return false;
        for (k = objOwnedHead(x); k; k = k->next) if (!takeGlobalSafeNode(root, k, depth + 1)) return false;
    } else if (node->okind == O_Array) {
        Arr* a = (Arr*)node;
        if (arrValues(a)) for (i = 0; i < a->length; i++) if (!takeGlobalSafeRef(root, arrItems(a)[i])) return false;
        for (k = a->parts ? a->parts->head : NULL; k; k = k->next) if (!takeGlobalSafeNode(root, k, depth + 1)) return false;
    } else if (node->okind == O_Lambda) {
        Lam* l = lamOfOwned(node);
        for (i = 0; i < l->ncaps; i++) if (!takeGlobalSafeRef(root, lamCaps(l)[i])) return false;
        for (k = l->store.head; k; k = k->next) if (!takeGlobalSafeNode(root, k, depth + 1)) return false;
    }
    return true;
}
FIRE_FN bool takeGlobalSafe(Owned* o) {
    if (takeGlobalSafeNode(o, o, 0)) return true;
    fireError("ArgumentException", "'TakeGlobal': the value points to an object of this thread that it does not own - the main program would reach it. Take it along "
        "(TakeGlobal(Takes.Locals), Takes.All), let the value own it (TakeTo) or keep it in this thread (TakeGlobal(true)).");
    return false;
}
FIRE_FN void takeGlobalMain(Owned* o) {
    bool ss = sectionScopeEnter(true);
    if (o->owner) ownUnlink(o);
    ownLink(g_domainRoot, o);   /* (domainLink: shared from now on - it and what it owns) */
    if (o->okind == O_Lambda) refShare(LamV(lamOfOwned(o)));
    takeGlobalRehome(o, 0);
    sectionScopeExit(ss);
}

/* A method of an object of the main program's globals, called from a fire thread: a job of the main program - the thread waits (and yields) for its result
 * or exception. An argument object of the thread goes with it only when it is fresh or taken (it travels in the argument list of the call, `al`). */
FIRE_FN Value globalsCall(Value self, MsgFn fn, const Value* args, uint32_t n, const char* name) {
    OwnList* al = g_argIn;
    JobReq* j;
    ActorReply* reply;
    Req q;
    uint32_t i;
    g_argIn = NULL;
    for (i = 0; i < n; i++) {
        Owned* o = ownedOf(args[i]);
        if (mainGlobalsKind(args[i], o && al && o->owner == al) == 2) { g_pendingTake = NULL; mainNeedsWord(NULL, name); return Undef(); }
    }
    g_pendingTake = NULL;
    j = (JobReq*)fire_malloc(sizeof(JobReq));
    if (!j) allocFailed();
    j->lam = Undef();
    j->fn = fn;
    j->n = n + 1;
    j->args = (Value*)fire_malloc((n + 1) * sizeof(Value));
    j->holder = (OwnList*)fire_malloc(sizeof(OwnList));
    if (!j->args || !j->holder) allocFailed();
    ownListInit(j->holder, 0, NULL);
    j->args[0] = self;
    for (i = 0; i < n; i++) {
        Value a = args[i];
        if (mainGlobalsKind(a, true) == 1) moveToMain(&a, j->holder, false);
        if (a.kind == K_String) a = strCross(a);
        retain(a);   /* (jobFree lets go of every argument) */
        j->args[i + 1] = a;
    }
    reply = replyNew();
    j->reply = reply;
    q.sec = NULL; q.job = j;
    reqPush(q);
    fire_atomic_or(&g_attn, ATTN_SECT);
    notifyEvent();
    return awaitReplyOf(reply);
}

/* ---- Channel (docs/ROADMAP_TASKS.md step 9, the VM: fire.Runtime.Channels): a bounded queue between threads. A node is an int handle, counted (every end -
 * every Channel object - holds one count); what travels belongs to `hold` until it is received, the last end destroys what is left. Send waits while it is
 * full, Receive while it is empty (the task parks, the scheduler serves). */
typedef struct ChanNode {
    fire_atomic32 refs;
    fire_atomic32 count;    /* (a mirror of n for the waits, written under m) */
    fire_atomic32 closed;
    fire_mutex m;
    Value* buf;
    uint32_t cap, head, n;
    uint32_t room;   /* the size of `buf` (cap, or more once a watch pushed beyond it: chanPushAny) */
    OwnList hold;
    struct ChanNode* nextMain;   /* made by the main program: in g_mainChans (closed at its end when the threads that are left stand still) */
    struct ChanNode** prevMain;
} ChanNode;
/* The end of the program (the user: "Stillstand + Zeitlimit"): the channels the main program made (under g_mainChansM), the fire threads that wait in a
 * channel or for a socket (g_idleThreads: when it is all of them, nobody goes on), the limit of the wait (`#endwait`, ms; -1: none). */
extern FIRE_RT_DATA ChanNode* g_mainChans;
extern FIRE_RT_DATA fire_mutex g_mainChansM;
extern FIRE_RT_DATA int64_t g_endWaitMs;
FIRE_FN void chanCloseMainMade(void) {
    ChanNode* n;
    fire_mutex_lock(&g_mainChansM);
    for (n = g_mainChans; n; n = n->nextMain) fire_atomic_storeRelease(&n->closed, 1);
    fire_mutex_unlock(&g_mainChansM);
    notifyEventAll();
}
/* `#endwait value` (undefined: no limit). */
FIRE_FN void fire_setEndWait(Value v) {
    int64_t ticks;
    if (v.kind == K_Undefined) g_endWaitMs = -1;
    else if (timeTicksOf(v, &ticks)) g_endWaitMs = ticks < 0 ? 0 : ticks / TICKS_PER_MS;
}
FIRE_FN ChanNode* chanOf(Value h) { return h.kind == K_Int && h.i ? (ChanNode*)(intptr_t)h.i : NULL; }
FIRE_FN bool fire_chanCanSend(void* c) { ChanNode* n = (ChanNode*)c; return fire_atomic_loadAcquire(&n->closed) != 0 || (uint32_t)fire_atomic_loadAcquire(&n->count) < n->cap; }
FIRE_FN bool fire_chanCanReceive(void* c) { ChanNode* n = (ChanNode*)c; return fire_atomic_loadAcquire(&n->closed) != 0 || fire_atomic_loadAcquire(&n->count) != 0; }
FIRE_FN Value fire_chan_new(Value cap) {
    ChanNode* n;
    int64_t c = cap.kind == K_Int ? cap.i : 16;
    if (c < 1) return fireError("ArgumentException", "The capacity of a channel must be at least 1.");
    if (c > 1 << 24) c = 1 << 24;
    n = (ChanNode*)fire_calloc(1, sizeof(ChanNode));
    if (!n) allocFailed();
    n->buf = (Value*)fire_malloc((size_t)c * sizeof(Value));
    if (!n->buf) allocFailed();
    n->cap = (uint32_t)c;
    n->room = n->cap;
    fire_atomic_store(&n->refs, 1);
    fire_mutex_init(&n->m);
    ownListInit(&n->hold, 0, NULL);
    if (!g_isThread) {
        fire_mutex_lock(&g_mainChansM);
        n->nextMain = g_mainChans;
        if (g_mainChans) g_mainChans->prevMain = &n->nextMain;
        n->prevMain = &g_mainChans;
        g_mainChans = n;
        fire_mutex_unlock(&g_mainChansM);
    }
    return Int((int64_t)(intptr_t)n);
}
FIRE_FN Value fire_chan_ref(Value h) { ChanNode* n = chanOf(h); if (n) fire_atomic_add(&n->refs, 1); return n ? h : Int(0); }
FIRE_FN Value fire_chan_release(Value h) {
    ChanNode* n = chanOf(h);
    uint32_t i;
    if (!n || fire_atomic_addAcqRel(&n->refs, (uint32_t)-1) != 1) return Undef();
    /* (the last end: what was not received is destroyed - had a receiver taken it, it would be gone with it too) */
    for (i = 0; i < n->n; i++) { Value v = n->buf[(n->head + i) % n->room]; if (v.kind == K_String) release(v); }
    destroyList(&n->hold);
    if (n->prevMain) {
        fire_mutex_lock(&g_mainChansM);
        *n->prevMain = n->nextMain;
        if (n->nextMain) n->nextMain->prevMain = n->prevMain;
        fire_mutex_unlock(&g_mainChansM);
    }
    free(n->buf);
    free(n);
    return Undef();
}
FIRE_FN Value fire_chan_close(Value h) { ChanNode* n = chanOf(h); if (n) { fire_atomic_storeRelease(&n->closed, 1); notifyEventAll(); } return Undef(); }
FIRE_FN Value fire_chan_closed(Value h) { ChanNode* n = chanOf(h); return Bool(!n || fire_atomic_loadAcquire(&n->closed) != 0); }
/* (a value that goes in without waiting, whatever the capacity - the text of a watch: lentWatchFire) */
FIRE_FN void chanPushAny(ChanNode* n, Value v) {
    fire_mutex_lock(&n->m);
    if (fire_atomic_loadAcquire(&n->closed)) { fire_mutex_unlock(&n->m); return; }
    if (n->n == n->room) {
        uint32_t room = n->room * 2, i;
        Value* buf = (Value*)fire_malloc((size_t)room * sizeof(Value));
        if (!buf) { fire_mutex_unlock(&n->m); allocFailed(); }
        for (i = 0; i < n->n; i++) buf[i] = n->buf[(n->head + i) % n->room];
        free(n->buf);
        n->buf = buf;
        n->head = 0;
        n->room = room;
    }
    if (v.kind == K_String) { v = strCross(v); retain(v); }
    n->buf[(n->head + n->n) % n->room] = v;
    n->n++;
    fire_atomic_storeRelease(&n->count, n->n);
    fire_mutex_unlock(&n->m);
    notifyEventAll();
}
FIRE_FN void lentWatchFire(LentWatch* w) {
    Value h = Int((int64_t)(intptr_t)w->node);
    chanPushAny((ChanNode*)w->node, w->text);
    release(w->text);
    fire_chan_release(h);
    free(w);
}
/* `__chan_watch(v, node, text)` (Net.Channel; the VM: ChannelWatch): 0 - v is a value; 1 - a living record, lent from now on: when the lending ends (it
 * dies, its owner moves it) `text` goes into the channel; 2 - another object, an array, a buffer, a lambda or something destroyed. */
FIRE_FN Value fire_chan_watch(Value v, Value h, Value text) {
    ChanNode* n = chanOf(h);
    LentWatch* w;
    void** have;
    if (v.kind != K_Class && v.kind != K_Array && v.kind != K_Buffer && v.kind != K_Lambda) return Int(0);
    if (v.kind != K_Class || !leafAlive(v) || !recordDesc(v) || !n) return Int(2);
    lentMark(v);
    w = (LentWatch*)fire_malloc(sizeof(LentWatch));
    if (!w) allocFailed();
    fire_atomic_add(&n->refs, 1);
    w->node = n;
    w->text = text.kind == K_String ? strCross(text) : text;
    retain(w->text);
    fire_mutex_lock(&g_lentM);
    have = ptrMapFind(&g_lentWatch, asObj(v));
    w->next = have ? (LentWatch*)*have : NULL;
    ptrMapPut(&g_lentWatch, asObj(v), w);
    fire_mutex_unlock(&g_lentM);
    return Int(1);
}
FIRE_FN Value fire_chan_count(Value h) { ChanNode* n = chanOf(h); return Int(n ? (int64_t)fire_atomic_loadAcquire(&n->count) : 0); }
/* (the wait of Send/Receive: parks until `pred`, the token of the task or the deadline (0: none); false - the exception is set, or terminate - when it ended
 * without `pred`) */
FIRE_FN bool chanWait(ChanNode* n, bool (*pred)(void*), int64_t deadline) {
    CancelNode* token = fire_curToken();
    int64_t until = deadline;
    int32_t held;
    int state;
    if (pred(n)) return true;
    if (token) {
        int64_t t = cancelDeadline(token);
        if ((state = cancelState(token)) != 0) { fire_throwCancelled(state); return false; }
        if (t && (!until || t < until)) until = t;
    }
    held = sectionYieldBegin();
    stillEnter();
    if (token) {
        TokWait w;
        w.pred = pred; w.ctx = n; w.token = token;
        if (g_isThread) blockUntil(fire_tokWaitPred, &w, true, until); else blockUntilServing(fire_tokWaitPred, &w, true, until);
    } else if (g_isThread) blockUntil(pred, n, true, until);
    else blockUntilServing(pred, n, true, until);
    stillLeave();
    sectionYieldEnd(held);
    if (pred(n)) return true;
    if (token && (state = cancelState(token)) != 0) { fire_throwCancelled(state); return false; }
    if (deadline && steadyMs() >= deadline) { fire_throwCancelled(2); return false; }
    startLeave();   /* (terminate) */
    return false;
}
/* `ch.Send(v)`: waits while it is full; false when it is closed (nothing moved). An object, array, buffer or lambda goes only when the call owns it (`owned`:
 * fresh, copied, taken) - it moves to the channel like `handover` (a record keeps its identity); a record without a word is lent (lentMark: its owner keeps
 * it); a string goes as a copy for another thread. */
FIRE_FN Value fire_chan_send(Value h, Value v, Value owned, OwnList* list) {
    ChanNode* n = chanOf(h);
    Owned* o;
    bool moves = false;
    (void)list;
    if (!n || fire_atomic_loadAcquire(&n->closed)) return Bool(false);
    o = ownedOf(v);
    if (o && (v.kind == K_Lambda || leafAlive(v)) && !(o->okind == O_Object && (o->flags & 8))) {
        if (!(owned.kind == K_Bool && owned.i) && v.kind == K_Class && recordDesc(v)) lentMark(v);   /* (a record without a word: lent) */
        else {
            if (!(owned.kind == K_Bool && owned.i))
                return fireError("ArgumentException", "Channel.Send: an object goes into a channel only with a word - 'copy x' (a copy) or 'take x' (moved) - or fresh ('new', the result of a call).");
            if (!handoverFree(&v, 1)) return Undef();
            moves = true;
        }
    }
    if (!chanWait(n, fire_chanCanSend, 0)) return Undef();
    fire_mutex_lock(&n->m);
    if (fire_atomic_loadAcquire(&n->closed) || n->n >= n->cap) { fire_mutex_unlock(&n->m); return Bool(false); }
    if (moves) {
        Value out = v;
        bool record = v.kind == K_Class && recordDesc(v) != NULL;
        if (v.kind == K_Lambda) { if (o->owner) ownUnlink(o); ownLink(&n->hold, o); retain(v); }
        else handOverAllEx(&v, &out, 1, &n->hold, !record || lentIs(v));   /* (a lent record that moves: the readers' references end) */
        v = out;
    } else if (v.kind == K_String) { v = strCross(v); retain(v); }
    else if (isRef(v)) retain(v);
    n->buf[(n->head + n->n) % n->room] = v;
    n->n++;
    fire_atomic_storeRelease(&n->count, n->n);
    fire_mutex_unlock(&n->m);
    notifyEventAll();
    return Bool(true);
}
/* `ch.Receive(limit)` / `ch.TryReceive()` (wait false): the next value, for `list` (the receiving call) - or undefined when the channel is closed and empty
 * (TryReceive: also when nothing is there now); TimeoutException when `limit` ran out. */
FIRE_FN Value fire_chan_receive(Value h, Value limit, Value wait, OwnList* list) {
    ChanNode* n = chanOf(h);
    int64_t deadline = 0;
    Value v;
    Owned* o;
    if (!n) return Undef();
    if (!(wait.kind == K_Bool && !wait.i)) {
        if (limit.kind != K_Undefined) {
            int64_t ticks;
            if (!timeTicksOf(limit, &ticks)) return fireError("ArgumentException", "Receive expects a time value (5s, 200ms) or undefined.");
            deadline = steadyMs() + (ticks + TICKS_PER_MS - 1) / TICKS_PER_MS;
            if (deadline == 0) deadline = 1;
        }
        if (!chanWait(n, fire_chanCanReceive, deadline)) return Undef();
    }
    fire_mutex_lock(&n->m);
    if (n->n == 0) { fire_mutex_unlock(&n->m); return Undef(); }
    v = n->buf[n->head];
    n->head = (n->head + 1) % n->room;
    n->n--;
    fire_atomic_storeRelease(&n->count, n->n);
    if (v.kind == K_Class && fire_atomic_loadAcquire(&g_lentCount)) lentJoin();   /* (it may be lent: this strand reads it from now on - before it looks at it) */
    o = ownedOf(v);
    if (o && o->owner == &n->hold) { ownUnlink(o); ownLink(list, o); }
    fire_mutex_unlock(&n->m);
    notifyEventAll();
    if (isRef(v) && refOf(v)->rc != IMMORTAL) poolPush(refOf(v));   /* (its count goes to the statement) */
    return v;
}

/* ---- `sync`: the copy writes back into its original (last writer wins). Cases for a reference (THREADING_DESIGN 4.3):
 *   A: copy has an object, original has none -> a new independent copy for the original;  B: copy has none, original has one -> the original loses it
 *   (destroyed if the original's object owned it);  C: both have one -> the reference stays (a full sync goes into it). */
FIRE_FN void syncFields(Obj* src, Obj* tgt, bool flat);
FIRE_FN Value syncSingle(Value src, Value tgt, Obj* container, bool flat) {
    bool srcObj = src.kind == K_Class, tgtObj = tgt.kind == K_Class;
    uint32_t i;
    if (srcObj && tgtObj) {
        if (!flat) syncFields(asObj(src), asObj(tgt), false);
        return tgt;
    }
    if (srcObj) {
        DeepCopier c;
        Value r;
        copierInit(&c, objOwned(container));
        c.cross = true;
        r = copierRun(&c, src);
        copierFree(&c);
        return r;
    }
    if (tgtObj) {
        Obj* t = asObj(tgt);
        if (objOwns(container, &t->h)) { ownUnlink(&t->h); destroy(t); }
        return src;
    }
    if (src.kind == K_Array) {
        Arr* sa;
        Arr* oldArr;
        Arr* na;
        Value result;
        if (!ownedOf(src)) return destroyedError(src);
        sa = arrOf(src);
        oldArr = (tgt.kind == K_Array && ownedOf(tgt)) ? arrOf(tgt) : NULL;
        na = allocArr(sa->length, objOwned(container));
        result = ArrV(na);
        if (!arrCopyTyped(na, sa))   /* (a copy of a typed array is typed; a packed one copies its numbers) */
        for (i = 0; i < sa->length; i++) {
            Value oldElem = (oldArr && i < oldArr->length) ? arrItems(oldArr)[i] : Undef();
            arrItems(na)[i] = syncSingle(arrItems(sa)[i], oldElem, container, flat);
            retain(arrItems(na)[i]);
        }
        if (oldArr && oldArr->parts) {
            /* (an element the old array owned - a literal's, SPEC 2.1 - that stays in the new one goes over to it before the old one dies) */
            for (i = 0; i < na->length && arrValues(na); i++) {
                Owned* e = ownedOf(arrItems(na)[i]);
                if (e && e->owner == oldArr->parts) {
                    if (!na->parts) na->parts = newPartsList(&na->h);
                    ownUnlink(e);
                    ownLink(na->parts, e);
                }
            }
        }
        if (oldArr && objOwns(container, &oldArr->h)) destroyLeaf(&oldArr->h);
        return result;
    }
    if (src.kind == K_Buffer) {
        Buf* sb;
        Buf* nb;
        if (!ownedOf(src)) return destroyedError(src);
        sb = bufOf(src);
        nb = bufCopy(sb, objOwned(container));
        if (tgt.kind == K_Buffer && ownedOf(tgt) && objOwns(container, &bufOf(tgt)->h)) destroyLeaf(&bufOf(tgt)->h);
        return BufV(nb);
    }
    if (src.kind == K_Lambda || isPtr(src)) takingViolation("'sync' does not support lambda or pointer values.");
    return strCross(src);   /* (a string goes back to the original's thread as a copy) */
}
FIRE_FN void syncFields(Obj* src, Obj* tgt, bool flat) {
    uint32_t i;
    for (i = 0; i < src->nfields; i++) {
        Value s = objFields(src)[i], t = objFields(tgt)[i];
        Value n = syncSingle(s, t, tgt, flat);
        retain(n);
        objFields(tgt)[i] = n;
        release(t);
    }
    if (src->nraw && src->nraw == tgt->nraw) memcpy(objRaw(tgt), objRaw(src), src->nraw);   /* (the packed fields: numbers) */
}

/* The walk of syncFields without writing anything (`[NoCopy]`, SPEC 5.12): case A of anything that reaches an instance of a `[NoCopy]` class, and case C of a
 * full sync whose source is one (its fields would go into another instance), are the ArgumentException; case C of the same instance or of `sync flat`, and
 * case B, copy nothing. The same walk as SyncEngine.RequireNoCopyFields in the VM. `seen`: the source objects visited (a cycle). */
FIRE_FN bool syncNoCopyFields(Obj* src, Obj* tgt, bool flat, CopyMap* seen);
FIRE_FN bool syncNoCopySingle(Value src, Value tgt, bool flat, CopyMap* seen) {
    uint32_t i;
    if (src.kind == K_Class && tgt.kind == K_Class) {
        Obj* s;
        if (flat || !leafAlive(src) || !leafAlive(tgt) || asObj(src) == asObj(tgt)) return true;
        s = asObj(src);
        if (FIRE_UNLIKELY(classNoCopy(s->cls))) { noCopyErrorOp(s->cls, true, "sync"); return false; }
        return syncNoCopyFields(s, asObj(tgt), false, seen);
    }
    if (src.kind == K_Class) return noCopyFree(src, "sync");
    if (tgt.kind == K_Class || src.kind != K_Array || !ownedOf(src)) return true;
    {
        Arr* sa = arrOf(src);
        Arr* oldArr = (tgt.kind == K_Array && ownedOf(tgt)) ? arrOf(tgt) : NULL;
        for (i = 0; i < sa->length; i++)
            if (!syncNoCopySingle(arrItems(sa)[i], (oldArr && i < oldArr->length) ? arrItems(oldArr)[i] : Undef(), flat, seen)) return false;
    }
    return true;
}
FIRE_FN bool syncNoCopyFields(Obj* src, Obj* tgt, bool flat, CopyMap* seen) {
    uint32_t i;
    if (copyMapFind(seen, src)) return true;
    copyMapPut(seen, src, Undef());
    for (i = 0; i < src->nfields; i++)
        if (!syncNoCopySingle(objFields(src)[i], i < tgt->nfields ? objFields(tgt)[i] : Undef(), flat, seen)) return false;
    return true;
}

/* `sync x` / `sync flat x` (also the `try` forms: there is only one thread at a time, so nothing is ever busy): true, or `undefined` when the original does
 * not exist any more. */
FIRE_FN Value syncValue(Value v, bool flat) {
    Obj* copy;
    Obj* original;
    void** slot;
    bool known, ss;
    if (v.kind != K_Class) return kindError("sync on a value of type %s which is not an object.", v.kind);
    copy = asObj(v);
    /* (the original is written while the main program is held: a section - also when it is not in the shared domain, which costs only a short wait.
     * An original of another fire thread is not held by it: docs/ROADMAP_TASKS.md 1e, open.) */
#ifdef FIRE_NO_GIL
    {
        /* (an original of another fire thread: that thread's section; else - the main program's - a section of the main program) */
        void** ow;
        ThreadRec* owner;
        fire_mutex_lock(&g_originM);
        ow = ptrMapFind(&g_originOwner, copy);
        owner = ow ? (ThreadRec*)*ow : NULL;
        if (owner) fire_atomic_add(&owner->refs, 1);
        fire_mutex_unlock(&g_originM);
        if (owner && owner != g_self) {
            int32_t held = sectionYieldBegin();   /* (no section of the main program is held while waiting for another thread) */
            SectionReq* q = threadRecAsk(owner);
            Value r;
            threadRecDrop(owner);
            fire_mutex_lock(&g_originM);
            slot = ptrMapFind(&g_originOf, copy);
            known = slot != NULL;
            original = slot ? (Obj*)*slot : NULL;
            fire_mutex_unlock(&g_originM);
            if (!known) { threadRecDone(q); sectionYieldEnd(held); fatal("sync: this object is not a 'taking' copy (no SyncOrigin set)."); }
            r = Undef();
            if (original) {
                CopyMap seen = {0};
                bool ok = syncNoCopyFields(copy, original, flat, &seen);
                copyMapFree(&seen);
                if (ok) { syncFields(copy, original, flat); r = Bool(true); }
            }
            threadRecDone(q);
            sectionYieldEnd(held);
            return r;
        }
        if (owner) threadRecDrop(owner);
    }
    ss = sectionScopeEnter(g_domainOn);
#else
    ss = false;   /* (the GIL holds the others) */
#endif
    fire_mutex_lock(&g_originM);
    slot = ptrMapFind(&g_originOf, copy);
    known = slot != NULL;
    original = slot ? (Obj*)*slot : NULL;
    fire_mutex_unlock(&g_originM);
    if (!known) { sectionScopeExit(ss); fatal("sync: this object is not a 'taking' copy (no SyncOrigin set)."); }
    if (!original) { sectionScopeExit(ss); return Undef(); }
    {
        CopyMap seen = {0};
        bool ok = syncNoCopyFields(copy, original, flat, &seen);
        copyMapFree(&seen);
        if (!ok) { sectionScopeExit(ss); return Undef(); }   /* (the ArgumentException: nothing was written back) */
    }
    syncFields(copy, original, flat);
    sectionScopeExit(ss);
    return Bool(true);
}

/* The start of a thread: what the spawner copied for it now belongs to its global scope. */
FIRE_FN void adoptTravel(OwnList* into) {
    OwnList* t = g_travel;
    Owned* o;
    g_travel = NULL;
    if (!t) return;
    for (o = t->head; o; o = o->next) o->owner = into;
    if (t->head) {
        if (into->tail) { into->tail->next = t->head; t->head->prev = into->tail; } else into->head = t->head;
        into->tail = t->tail;
    }
    free(t);
}

/* `leave`: the thread that calls it goes straight into the unwinding. */
FIRE_FN void leaveNow(void) { startLeave(); }

/* `terminate(value)`: the first call wins; every thread notices at its next safe point (or wait) and leaves. */
FIRE_FN void terminateRequest(Value v);
FIRE_FN void terminateNow(Value v) { terminateRequest(v); startLeave(); }
/* (the request alone: the end of the program asks the threads that are left to leave - the main program itself goes on) */
FIRE_FN void terminateRequest(Value v) {
    bool first;
    fire_mutex_lock(&g_thrM);
    first = !terminateRequested();
    if (first) {
        if (v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer) {   /* the value outlives the scope that created it */
            Owned* o = ownedOf(v);
            if (o) { if (o->owner) ownUnlink(o); ownLink(&g_terminateOwn, o); }
        } else { v = strCross(v); retain(v); }   /* (the main program reads it) */
        g_terminate.value = v;
        fire_atomic_store(&g_terminate.requested, 1);
    }
    fire_mutex_unlock(&g_thrM);
    if (first) {
        fire_atomic_or(&g_attn, ATTN_ALL);
        notifyEventAll();
    }
}
/* The value of `terminate` (after it was requested). */
FIRE_FN Value terminateValue(void) {
    Value v;
    fire_mutex_lock(&g_thrM);
    v = g_terminate.value;
    fire_mutex_unlock(&g_thrM);
    return v;
}

/* A fire thread ends with an exception that nothing caught: it unwinds (finally blocks run) and the exception goes to the main program. */
FIRE_FN Value threadUnhandled(Value exception) {
    /* (it belongs to nobody on its journey - excTravel took it from its scope: the scopes and the global scope of this thread, which go in the usual way,
     * destructors included, do not destroy it. It waits in the queue, with what it holds - strings as copies for the main program, the objects it owns -, until
     * the main program delivers it to its `catch threads` handler, which owns it; references to objects of this thread that the exception does not own are
     * dead then) */
    { Owned* eo = ownedOf(exception); if (eo) replyCrossTree(eo); }
    exitExcAdd(&g_exitExc, exception);   /* (it waits here until the thread has ended - its scopes and its global scope are gone: threadEntry hands it on) */
    startLeave();
    return Undef();
}

/* `catch threads(...)` and `catch terminate(...)`: generated functions, registered when the program starts. */
typedef struct ThreadsCatch { int32_t typeId; Value (*fn)(Value); } ThreadsCatch;
extern FIRE_RT_DATA ThreadsCatch* g_threadsCatches;
extern FIRE_RT_DATA uint32_t g_threadsCatchCount, g_threadsCatchCap;
extern FIRE_RT_DATA Value (*g_terminateFn)(Value);
FIRE_FN void registerThreadsCatch(int32_t typeId, Value (*fn)(Value)) {
    g_threadsCatches = (ThreadsCatch*)fire_growPush(g_threadsCatches, &g_threadsCatchCount, &g_threadsCatchCap, sizeof(ThreadsCatch));
    g_threadsCatches[g_threadsCatchCount].typeId = typeId;
    g_threadsCatches[g_threadsCatchCount].fn = fn;
    g_threadsCatchCount++;
}
FIRE_FN void registerTerminateCatch(Value (*fn)(Value)) { g_terminateFn = fn; }

/* Host services: native code on a thread of its own (the thread of a window manager, `#import "windows"`) asks the main program to run something at its next
 * safe point - with the GIL and the real globals, like a job. Holds keep the program alive at its end (windows that are still open). */
extern FIRE_RT_DATA fire_atomic32 g_hostPending;
extern FIRE_RT_DATA fire_atomic32 g_hostHolds;   /* (a signed count in an unsigned word) */
typedef void (*HostService)(void);
extern FIRE_RT_DATA HostService* g_hostServices;
extern FIRE_RT_DATA uint32_t g_hostServiceCount, g_hostServiceCap;
/* Registered by the main program (a package that runs a thread of its own, once). */
FIRE_FN void hostAddService(HostService service) {
    g_hostServices = (HostService*)fire_growPush((void*)g_hostServices, &g_hostServiceCount, &g_hostServiceCap, sizeof(HostService));
    g_hostServices[g_hostServiceCount++] = service;
}
/* From any thread: the main program runs the host services at its next safe point. */
FIRE_FN void hostRequest(void) {
    fire_atomic_store(&g_hostPending, 1);
    fire_atomic_or(&g_attn, ATTN_SECT);
    notifyEvent();
}
/* From any thread: adds (or removes, negative) holds on the end of the program. */
FIRE_FN void hostHold(int32_t delta) {
    fire_atomic_add(&g_hostHolds, (uint32_t)delta);
    notifyEvent();
}
/* The main program: runs the host services if one was asked for. */
FIRE_FN void hostServe(void) {
    uint32_t i;
    const FireFnInfo* nat;
    if (fire_atomic_exchange(&g_hostPending, 0) == 0) return;
    g_noSyncDepth++;   /* (what a service runs - a window's event handler - runs for itself: its own safe points do not serve the queue) */
    nat = g_traceNat;
    g_traceNat = NULL;   /* (no native waits for its callbacks: they get no frame of one - a wait in a native runs it too) */
    for (i = 0; i < g_hostServiceCount; i++) {
        g_hostServices[i]();
        fire_cbReport();   /* (an exception of a callback in it: nobody waits for it here - SPEC 8.1.4) */
    }
    g_traceNat = nat;
    g_noSyncDepth--;
}

/* When the main program serves its queue by itself (docs/spec/THREADING_DESIGN.md section 7; `SetAutoSync`, the same values as fire.Runtime.GlobalJobsMode):
 * GJ_SAFEPOINTS (the default) at a loop's jump back and while waiting (`Sleep`, the wait functions), GJ_SLEEP only while waiting, GJ_SYNC never (`#nosync`);
 * `sync globals` and the end of the program always. A call (function entry) and a native call (`print`) are no safe points for it - as in the VM. */
enum { GJ_SYNC = 0, GJ_SAFEPOINTS = 1, GJ_SLEEP = 2 };
extern FIRE_RT_DATA uint8_t g_globalJobs;
/* A `catch threads` handler that nothing matches: the exception is reported and the program ends like with an exception that nothing caught in the main program
 * (SPEC 7.6) - the open scopes and the globals are destroyed, destructors included, the exception dies last, exit code 1. */
#ifdef FIRE_VM
void fire_vmMainFail(Value e);   /* (vm_core.c: the VM ends the script as at its bottom handler) */
#endif
FIRE_FN void threadExceptionFail(Value e) {
    reportUnhandled(e);
#if defined(FIRE_VM)
    fire_vmMainFail(e);
#elif defined(FIRE_EXCEPTIONS) && !defined(FIRE_LIBRARY)
    fire_failEnd(e);
#else
    exitNow(1);
#endif
}
/* What nobody could take at the end of the program - the program failed already, or it ends by `terminate`/`leave` - is reported like an exception that no handler
 * matches (the line of its thread ends its trace), destroyed with its destructor and what it owns, and the exit code is 1 (SPEC 7.6). A signal that is on its way
 * (`terminate`) does not interrupt the destructors: they are the end of the program. */
FIRE_FN void pendingExcReportOne(Value e) {
    uint8_t leaving = g_leaving;
    reportUnhandled(e);
    g_failExit = 1;
    g_leaving = 1;
    excDiscard(e);
    g_leaving = leaving;
}
FIRE_FN void pendingExcReportAll(void) {
    Value e;
    while (pendingExcPop(&e)) pendingExcReportOne(e);
}
/* The exceptions of the fire threads (and of the jobs) that reached the main program: `catch threads`, or the program ends. The handler is a catch block: the exception
 * belongs to the scope of the handler (excCatch) and dies when the handler is left, with its destructor and what it owns - unless the handler took it out (`keep = take e`);
 * a `keep = e` without take points to a dead object after that (the DestroyedException), as in a `catch` of the thread's own. */
FIRE_FN void deliverThreadExceptions(void) {
    Value e;
    while (!g_unwind.active && pendingExcPop(&e)) {
        Value (*handler)(Value) = NULL;
        uint32_t i;
        if (g_failExit) { pendingExcReportOne(e); continue; }   /* (the program has failed already and ends: no handler any more - reported, destroyed, as at the end of the program) */
        for (i = 0; i < g_threadsCatchCount; i++)
            if (g_threadsCatches[i].typeId < 0 || excMatches(e, g_threadsCatches[i].typeId)) { handler = g_threadsCatches[i].fn; break; }
        if (!handler) { threadExceptionFail(e); break; }
        {
            OwnList scope = scopeList(poolMark());
#ifdef FIRE_VM
            scope.depth = FIRE_VM_SCOPE_LIST;   /* (a scope like those of the VM: Debug mode watches what points to the exception when it dies, vm_dangle.c) */
#endif
            uint8_t leaving = g_leaving;
            excCatch(e, &scope);
            g_noSyncDepth++;   /* (a handler runs for itself, as in the VM) */
            if (terminateRequested()) g_leaving = 1;   /* (the program ends by `terminate`, the exception of a thread that left on the way is still delivered: the handler is not interrupted by it) */
            handler(e);
            g_noSyncDepth--;
            leave(&scope);   /* (the exception dies here: its destructor is not interrupted either) */
            g_leaving = leaving;
        }
    }
    if (!pendingExcCount()) fire_atomic_and(&g_attn, ~(uint32_t)ATTN_MAIN);
}
/* The exceptions that nobody took when the program ends (`terminate`, a leave, a handler that threw): they are destroyed in the order they came, with their
 * destructors and what they own, without a message. `pendingExcClear` is the same without destructors, for the end of a script whose runtime is gone already. */
FIRE_FN void pendingExcDiscardAll(void) {
    Value e;
    while (pendingExcPop(&e)) excDiscard(e);
}
FIRE_FN void pendingExcClear(void) {
    g_zombies.quiet++;
    pendingExcDiscardAll();
    g_zombies.quiet--;
}
/* The main program at a safe point: what the fire threads left for it - their exceptions, and (as the mode says: `waiting` = Sleep or a wait function, else a loop's
 * jump back) the sections, jobs and host services. */
FIRE_FN void mainPoll(bool waiting) {
    deliverThreadExceptions();
    if (!(g_globalJobs == GJ_SAFEPOINTS || (waiting && g_globalJobs == GJ_SLEEP))) return;
    /* (not inside a running job: its own safe points would run the next jobs nested, before it ends - out of order; not in a destructor, a host service, a
     * `catch threads` handler; the VM does not either) */
    if (!g_unwind.active && g_jobDepth == 0 && g_noSyncDepth == 0) {
#ifdef FIRE_NO_GIL
        /* (a loop's safe point right after the main program served the threads FIRE_DRAIN_MS long: first its own turn as long - a thread that writes
         * the globals without a pause gets half of the time, not all of it; a wait serves at once) */
        if (waiting || g_drainRest == 0 || steadyMs() >= g_drainRest) { g_drainRest = 0; drainQueue(); }
#else
        drainQueue();
#endif
        hostServe();
    }
}

FIRE_COLD FIRE_FN bool pollSlow(bool loop) {
#ifdef FIRE_TASKS
    /* (a task on the waiting main program's thread: it gives the thread back when the main program's time or an event has come) */
    if ((g_attnMask & ATTN_HOME) && (fire_atomic_load(&g_attn) & ATTN_HOME) && fire_homePoll()) { g_tick = 4096; gilYield(); }
#endif
#ifdef FIRE_NO_GIL
    /* (someone waits for the readers of the globals' lock to leave: this thread does at this safe point - a loop's jump back or the entry of a
     * function - and not only when its tick runs out. What it read from the globals and holds in a temporary is its own - FIRE_DOM_TAKE.) */
    if ((g_attnMask & ATTN_DOM) && g_domHeld && (fire_atomic_load(&g_attn) & ATTN_DOM)) { g_tick = 4096; gilYield(); }
#endif
    if (g_leaving) return false;
    if (terminateRequested()) { startLeave(); return true; }
    if (g_attnMask & ATTN_MAIN) {
#ifdef FIRE_NO_GIL
        fire_atomic_add(&g_domChanges, 1);   /* (the main program runs what the threads left for it: jobs, sections, handlers - FIRE_DOM_STALE) */
#endif
        if (loop) mainPoll(false); else deliverThreadExceptions();
    }
#ifdef FIRE_NO_GIL
    if (g_attnMask & ATTN_PEER) { threadServe(); if (loop) threadServeCalls(); }
#endif
    return g_unwind.active != 0;
}

/* A safe point for the signals (function entry, after a native function that waits): now and then the GIL is offered to the other threads, and the signals are
 * looked at - not the queue (ATTN_SECT). True when a leave/an exception is unwinding because of it. */
FIRE_FN bool pollSignals(void) {
    if (FIRE_UNLIKELY(--g_tick <= 0 || FIRE_PLAT_PREEMPTED())) { g_tick = 4096; gilYield(); if (FIRE_UNLIKELY(g_guard & FIRE_GUARD_OOM)) { fire_guardTrip(); return g_unwind.active != 0; } }
    if (FIRE_LIKELY(!(fire_atomic_load(&g_attn) & g_attnMask & ~(uint32_t)ATTN_SECT))) return false;
    return pollSlow(false);
}

/* A method on a fire thread, after the safe point of its entry (pollSignals): there the thread may have let go of the read side of the globals' lock
 * (with the GIL: of the GIL) - the main program may have destroyed `self` meanwhile, if it is an object of the shared domain. Its caller checked it before
 * the safe point; it is checked again (leafAlive takes the read side anew for it). The main program needs no check: a thread changes the domain only in a
 * section, and pollSignals grants none. */
/* The state of a typed array the generated code keeps in C helpers across a loop (CppGenerator Flow.Arrays: its data, its length) - of an array of the
 * shared domain: after a safe point of the loop it may be stale. A fire thread that let go of the read side there (g_domReader 1): the main program may
 * have changed or destroyed the array meanwhile; the main program: a section or what it ran for the threads may have (g_domChanges, counted by them). Then
 * the helpers are checked again - leafAlive takes the read side anew. A thread that still holds the read side, a main program that ran nobody: nothing
 * changed. With the GIL: always. */
#if defined(FIRE_NO_GIL)
#define fire_domSeen() fire_atomic_load(&g_domChanges)
#define FIRE_DOM_STALE(seen) (g_domReader == 1 || (g_domReader == 0 && fire_atomic_load(&g_domChanges) != (seen)))
#else
#define fire_domSeen() 0u
#define FIRE_DOM_STALE(seen) ((void)(seen), 1)
#endif
#if defined(FIRE_NO_GIL)
#define FIRE_SELF_LOST(s) (FIRE_UNLIKELY(g_domReader == 1) && (s).kind == K_Class && !leafAlive(s))
#else
#define FIRE_SELF_LOST(s) (FIRE_UNLIKELY(g_isThread) && (s).kind == K_Class && !leafAlive(s))
#endif
/* (the entry of a generated function with threads: a pending signal - pollSignals - and a lost `this`) */
#define FIRE_POLL_GUARD(r) do { if (FIRE_UNLIKELY(pollSignals())) return r; } while (0)
#define FIRE_SELF_GUARD(s, r) do { if (FIRE_SELF_LOST(s)) { destroyedErrorP(&(s)); return r; } } while (0)

/* A loop's jump back: like pollSignals, and the main program serves its queue there (ATTN_SECT is in its mask only in the mode `safepoints`). */
FIRE_FN bool pollLoop(void) {
    if (FIRE_UNLIKELY(--g_tick <= 0 || FIRE_PLAT_PREEMPTED())) { g_tick = 4096; gilYield(); if (FIRE_UNLIKELY(g_guard & FIRE_GUARD_OOM)) { fire_guardTrip(); return g_unwind.active != 0; } }
    if (FIRE_LIKELY(!(fire_atomic_load(&g_attn) & g_attnMask))) return false;
    return pollSlow(true);
}

/* `sync globals`: serves the queue (main program) and gives the other threads a turn; a thread gets 0. */
FIRE_FN int64_t syncGlobals(void) {
    int64_t handled = 0;
    /* (not mainPoll: its automatic processing would run the queue without counting it - `sync globals` counts what it processes, as in the VM) */
    if (!g_isThread) { deliverThreadExceptions(); handled = drainQueue(); if (!g_unwind.active) hostServe(); }
    gilYield();
    return handled;
}

/* `Sleep`: this thread sleeps - with the GIL released, so the others run. It is not deaf: `terminate` ends it at once, and the main program serves what the
 * threads leave for it (sections, jobs, their exceptions) while it sleeps; whatever that raises ends the sleep. */
FIRE_FN bool fire_sleepWake(void* ctx) {
    (void)ctx;
    if (!g_isThread) mainPoll(true);
    return g_unwind.active != 0;
}
/* A wait function of a device (or any wait that is not `Sleep`): waits with blockUntil until `pred(ctx)`, and the main program serves meanwhile, like `Sleep`. */
typedef struct FireWaitServing { bool (*pred)(void*); void* ctx; } FireWaitServing;
FIRE_FN bool fire_waitServingPred(void* c) {
    FireWaitServing* w = (FireWaitServing*)c;
    if (!g_isThread) { mainPoll(true); if (g_unwind.active) return true; }
    return w->pred(w->ctx);
}
FIRE_FN bool blockUntilServing(bool (*pred)(void*), void* ctx, bool stopOnTerminate, int64_t deadlineMs) {
    FireWaitServing w;
    w.pred = pred;
    w.ctx = ctx;
    return blockUntil(fire_waitServingPred, &w, stopOnTerminate, deadlineMs);
}
FIRE_FN bool fire_neverReady(void* ctx) { (void)ctx; return false; }
FIRE_FN bool fire_waitHelping(bool (*pred)(void*), void* ctx, int64_t ms) {
#ifdef FIRE_TASKS
    if (!fire_curTask || g_isThread || !fire_atomic_load(&g_schedOn)) return false;
    if (ms > 0) blockUntil(pred ? pred : fire_neverReady, ctx, true, steadyMs() + ms);
    return true;
#else
    (void)pred; (void)ctx; (void)ms;
    return false;
#endif
}
FIRE_FN bool fire_frameWait(double seconds) { return fire_waitHelping(NULL, NULL, (int64_t)(seconds * 1000.0 + 0.5)); }
FIRE_FN void sleepTicks(int64_t ticks) {
    int32_t held;
    int64_t deadline;
    /* (`Sleep(0)` is a safe point too: the main program serves its queue once, as in the VM) */
    if (ticks <= 0) { if (!g_isThread) fire_sleepWake(NULL); gilYield(); return; }
    /* a thread sleeping inside a method of a shared object gives its section back for the sleep */
    held = sectionYieldBegin();
    deadline = steadyMs() + (ticks + TICKS_PER_MS - 1) / TICKS_PER_MS;
    {
        CancelNode* token = fire_curToken();
        if (token) {
            /* (a task that follows a token: the wait ends when it is cancelled, at the latest at its time limit) */
            TokWait w;
            int64_t limit = cancelDeadline(token);
            int state;
            w.pred = NULL; w.ctx = NULL; w.token = token;
            if (limit && limit < deadline) deadline = limit;
            if (!cancelState(token)) blockUntil(fire_tokWaitPred, &w, true, deadline);
            sectionYieldEnd(held);
            state = cancelState(token);
            if (state) fire_throwCancelled(state);
            return;
        }
    }
    blockUntil(fire_sleepWake, NULL, true, deadline);
    sectionYieldEnd(held);
}

/* The end of the main program: `terminate` runs its handler, then the main program waits for the fire threads (serving what they leave for it) before its
 * globals are destroyed. */
FIRE_FN bool fire_mainDone(void* ctx) {
    (void)ctx;
    deliverThreadExceptions();
    if (g_failExit) { clearUnwind(); pendingExcReportAll(); }   /* (the program failed - a handler threw, nothing caught one: the unwinding is over, what is left is reported) */
    drainQueue();
    if (!g_unwind.active) hostServe();
    return fire_atomic_load(&g_threadsLive) == 0 && pendingExcCount() == 0 && reqCount() == 0
#ifdef FIRE_TASKS
        && fire_atomic_load(&g_groupLive) == 0
#endif
         && ((int32_t)fire_atomic_load(&g_hostHolds) <= 0 || terminateRequested());
}
FIRE_FN void mainFinish(void) {
    uint32_t i;
    clearUnwind();
    g_leaving = 0;
    if (terminateRequested() && g_terminateFn) {
        g_leaving = 1;   /* no more signals while the handler runs */
        g_noSyncDepth++;
        g_terminateFn(terminateValue());
        g_noSyncDepth--;
        clearUnwind();
        g_leaving = 0;
    }
    /* (open windows of a window manager's thread hold the program, unless it is terminating; their cycles run here meanwhile) - when every fire thread
     * that is left waits in a channel, for a socket or in `process`, the channels of the main program close and the waits in `process` leave; `#endwait` after the end (60 s; the time counts while no
     * window holds the program) the threads that are still there are ended like with `terminate` */
    {
        int64_t from = steadyMs(), closedAt = 0;
        bool closed = false, ended = false;
        while (!blockUntil(fire_mainDone, NULL, false, steadyMs() + 50)) {
            uint32_t live = fire_atomic_load(&g_threadsLive);
            int64_t now = steadyMs();
            if ((int32_t)fire_atomic_load(&g_hostHolds) > 0
#ifdef FIRE_TASKS
                || fire_atomic_load(&g_groupLive) != 0
#endif
                ) { from = now; continue; }   /* (windows or handlers of the main program may still feed its channels) */
            /* (first the channels close; the threads they wake send what they still have to send - a message to an actor too. Only when everything
             * left stands still again do the waits in `process` end: an actor is not gone while a message to it may still come) */
            if (!closed && live > 0 && fire_atomic_load(&g_idleThreads) >= live) { closed = true; closedAt = now; chanCloseMainMade(); }
            else if (closed && !fire_atomic_load(&g_standstill) && now - closedAt >= 100 && live > 0 && fire_atomic_load(&g_idleThreads) >= live
                     && fire_atomic_load(&g_fdWaiters) == 0) {   /* (a thread that waits for a socket may still get work from outside) */
                fire_atomic_storeRelease(&g_standstill, 1);
                notifyEventAll();
            }
            if (!ended && live > 0 && g_endWaitMs >= 0 && now - from >= g_endWaitMs) {
                ended = true;
                fflush(stdout);
                fprintf(stderr, "fire: %u thread(s) still ran %g s after the end of the main program - ended like with terminate (#endwait sets the limit).\n",
                    (unsigned)live, (double)g_endWaitMs / 1000.0);
                terminateRequest(Undef());
            }
        }
    }
    /* (every thread has ended its fire code: nobody adds to the list any more - the lock only orders the reads after the writes; the joins wait outside it) */
    {
        PtrVec list;
        fire_mutex_lock(&g_thrM);
        list = g_threadList;
        g_threadList.items = NULL; g_threadList.count = 0; g_threadList.cap = 0;
        fire_mutex_unlock(&g_thrM);
        for (i = 0; i < list.count; i++) { ThreadSlot* sl = (ThreadSlot*)list.items[i]; fire_thread_join(sl->t); free(sl); }
        free(list.items);
    }
    lentLeave();     /* (the threads are gone: what was lent to the main program is dead, the graves go now and later ones at once) */
    pendingExcReportAll();   /* (what no `catch threads` handler took - the program ends by `terminate`, `leave` or a handler that threw: those exceptions are reported and die now) */
    g_leaving = 1;   /* the globals are destroyed now: nothing interrupts the destructors */
}

/* The exit code of the process: a `terminate` with a whole number gives it. */
FIRE_FN int mainExitCode(void) {
    if (g_failExit) return 1;   /* (an exception that nothing caught) */
    if (terminateRequested()) { Value v = terminateValue(); if (v.kind == K_Int) return (int)v.i; }
    return 0;
}

/* Sets up the locks of the threads (the generated main calls it first). */
FIRE_FN void fire_threadsInit(void) {
#ifdef FIRE_TASK_STATE
    fire_strandAttach();   /* (the main program's strand) */
#endif
#ifdef FIRE_TASKS
    g_homeState = fire_curTask;
#endif
    fire_mutex_init(&g_gil.m);
    { int i; for (i = 0; i < FIRE_GIL_SLOTS; i++) fire_cond_init(&g_gil.cv[i]); }
    fire_mutex_init(&g_evM);
    fire_cond_init(&g_evCv);
#ifdef FIRE_SLOT_SEGMENTS
    fire_mutex_init(&g_slotM);
#endif
    fire_mutex_init(&g_thrM);
    fire_mutex_init(&g_reqM);
    fire_mutex_init(&g_mailboxM);
    fire_mutex_init(&g_cancelM);
    fire_mutex_init(&g_originM);
    fire_mutex_init(&g_lentM);
    fire_mutex_init(&g_mainChansM);
#ifdef FIRE_NO_GIL
    fire_mutex_init(&g_targsM);
    fire_mutex_init(&g_registryM);
#endif
#if defined(FIRE_NO_GIL) && defined(FIRE_MODULES)
    fire_mutex_init(&g_pluginM);
#endif
#ifdef FIRE_NO_GIL
    fire_mutex_init(&g_dom.m);
    fire_cond_init(&g_dom.cv);
#endif
#ifdef FIRE_TASKS
    fire_mutex_init(&g_sched.m);
    fire_cond_init(&g_sched.cv);
#endif
    fire_atomic_store(&g_terminate.requested, 0);
    g_terminate.value = Undef();
    ownListInit(&g_terminateOwn, 0, NULL);
}
#endif  /* FIRE_THREADS */
#ifndef FIRE_THREADS
/* (a program without fire threads: no poller - the net package waits as before) */
FIRE_FN Value fire_fd_wait(Value fdv, Value ev, Value msv) { (void)fdv; (void)ev; (void)msv; return Int(-1); }
FIRE_FN Value fire_fd_wait_or(Value fdv, Value ev, Value msv, Value chv) { (void)fdv; (void)ev; (void)msv; (void)chv; return Int(-1); }
#endif

/* ---------------------------------------------------------------------------------------------------------------------
 * The global state, defined in the one translation unit that defines FIRE_RT_IMPLEMENTATION (the generated program, or the library of a package for the VM).
 * --------------------------------------------------------------------------------------------------------------------- */
#ifdef FIRE_RT_IMPLEMENTATION
#ifdef FIRE_HEAP_STATS
fire_atomic32 g_heapStrs, g_heapStrUnits;
#endif
void (*g_idlePump)(void) = NULL;
void (*g_idleWait)(int64_t ms) = NULL;
void (*g_idleWake)(void) = NULL;
fire_atomic32 g_idleOn, g_idleWaiting;
#if defined(FIRE_LIBRARY) && !defined(__cplusplus)
jmp_buf* g_libraryJump = NULL;
FireLibraryError g_libraryError;
const fire_host* g_libraryHost = NULL;
#ifndef FIRE_THREADS
HostService g_hostServices[8];
uint32_t g_hostServiceCount = 0;
fire_atomic32 g_hostPending;
#endif
#endif
#if defined(FIRE_THREADS) && defined(FIRE_DLL) && !defined(FIRE_TASK_STATE)
ThreadLocals* fire_tl(void) { return &fire_tlsBlock; }   /* (linkage "shared" on Windows: the block of the calling thread) */
#elif defined(FIRE_THREADS) && defined(FIRE_TLS_DLL)
/* (linkage "shared" on Windows with tasks: the slots of the calling system thread - the running task, the worker, its coroutine - for every DLL) */
static __thread FireTlsSlots fire_dllSlotsBlock;
__declspec(dllexport) FireTlsSlots* fire_dllSlots(void) { return &fire_dllSlotsBlock; }
#elif defined(FIRE_THREADS) && defined(FIRE_TASK_STATE)
#ifndef FIRE_TLS_EMULATED
FIRE_TLS ThreadLocals* fire_curTask = NULL;
#endif
#elif !(defined(FIRE_THREADS) && defined(FIRE_TLS_STRUCT))
#define FIRE_X(type, name, init) FIRE_TLS type FIRE_CC_NEAR_DATA name = init;
FIRE_THREAD_VARS(FIRE_X)
#undef FIRE_X
#endif
const UnitConvFn* g_unitTo = NULL;
const UnitConvFn* g_unitFrom = NULL;
UnitDef* g_ud = NULL;
uint32_t g_udCount = 0, g_udCap = 0;
bool g_dimsAdded = false;
const TextUnit* g_textUnits = NULL;
uint32_t g_textUnitCount = 0;
#ifdef FIRE_OBJ_POOL
ObjPool g_objPool;
#endif
#ifdef FIRE_SLOTS
SlotTable g_slots;
#ifdef FIRE_SLOT_SEGMENTS
fire_mutex g_slotM;
#endif
#endif
FireFieldPtr** g_fieldPtrs;
uint32_t g_fieldPtrCount, g_fieldPtrCap;
bool g_domainOn = false;
const ResEntry* g_resources = NULL;
const FireEnum* g_enums = NULL;
const ArrClass* g_arrClasses = NULL;
uint32_t g_arrClassCount = 0;
const ArrClass* g_arrClassesOwn = NULL;
uint32_t g_arrClassRoom = 0;
uint32_t g_enumCount = 0;
int g_resourceCount = 0;
int g_argc = 0;
char** g_argv = NULL;
fire_TArgsEntry* g_targsHead = NULL;
fire_TArgComposed* g_targsComposed = NULL;
#ifdef FIRE_REFLECTION
ProbeNode* g_probeNodes = NULL;
int64_t g_probeNextId = 1;
#endif
int64_t g_defaultTimeoutTicks = 30LL * 10000000;
uint32_t g_fireDeny = 0;
int32_t g_fireWindowLimit = -1;
int32_t g_fireWindowCount = 0;
EnumerateItemsFn g_enumerateItems = NULL;
#ifdef FIRE_THREADS
Gil g_gil;
fire_atomic32 g_gilWaiting;
fire_mutex g_evM;
fire_cond g_evCv;
uint64_t g_evCount = 0;
#ifdef FIRE_TASKS
FireWorker g_homeWorker;
fire_atomic32 g_evTick, g_homeSeen, g_groupLive;
int64_t g_homeUntil;
ThreadLocals* g_homeState;
#endif
fire_atomic32 g_attn;
TerminateState g_terminate;
fire_mutex g_thrM, g_reqM, g_mailboxM, g_cancelM;
#ifdef FIRE_NO_GIL
DomLock g_dom;
int32_t g_awayDepth;
int32_t g_mainOut;
fire_atomic32 g_sectServing;
int64_t g_drainRest;
fire_atomic32 g_sectHeld, g_sectWaiters;
fire_atomic32 g_lentEpoch = {1}, g_lentGraveN, g_lentReaderN, g_domChanges;
LentReader* g_lentReaders = NULL;
LentGrave* g_lentGraves = NULL;
#endif
fire_mutex g_lentM;
PtrMap g_lentOwner;
PtrMap g_lentWatch;
ChanNode* g_mainChans = NULL;
fire_mutex g_mainChansM;
fire_atomic32 g_idleThreads;
fire_atomic32 g_standstill;
fire_atomic32 g_fdWaiters;
int64_t g_endWaitMs = 60000;
#ifdef FIRE_NO_GIL
fire_mutex g_targsM;
fire_mutex g_registryM;
#endif
#if defined(FIRE_NO_GIL) && defined(FIRE_MODULES)
fire_mutex g_pkgLocks[FIRE_PKG_LOCKS];
static const char* g_pkgLockKeys[FIRE_PKG_LOCKS];
static uint32_t g_pkgLockCount = 0;
fire_mutex g_pluginM;
uint32_t fire_pkgLockIndex(const char* key) {
    uint32_t i;
    fire_mutex_lock(&g_registryM);
    for (i = 0; i < g_pkgLockCount && strcmp(g_pkgLockKeys[i], key) != 0; i++) { }
    if (i == g_pkgLockCount) {
        if (i == FIRE_PKG_LOCKS) fatal("more than 256 packages with natives call for a lock");
        fire_mutex_init(&g_pkgLocks[i]);
        g_pkgLockKeys[i] = key;   /* (a literal of the module's file: modules and plugins stay loaded) */
        g_pkgLockCount++;
    }
    fire_mutex_unlock(&g_registryM);
    return i + 1;
}
#endif
fire_atomic32 g_lentCount;
#ifdef FIRE_TASKS
FireSched g_sched;
fire_atomic32 g_schedReady;
fire_atomic32 g_schedOn;
FireTask* g_evWaiters = NULL;
FireTask* g_evKeyed[FIRE_EV_BUCKETS];
#ifndef FIRE_TLS_EMULATED
FIRE_TLS FireWorker* g_worker = NULL;
#endif
int64_t g_schedNextWake = INT64_MAX;
#endif
#ifdef FIRE_STR_CROSS
void (*g_domShareGlobals)(void) = NULL;
#endif
OwnList g_terminateOwn;
fire_atomic32 g_threadsLive;
fire_atomic32 g_traceThreads;
PtrVec g_threadList;
ValueQueue g_pendingExc;
PtrMap g_mailboxes;
OwnList* g_domainRoot = NULL;
ReqQueue g_reqs;
PtrMap g_originOf;
PtrMap g_copiesOf;
fire_mutex g_originM;
#ifdef FIRE_NO_GIL
PtrMap g_originOwner;
fire_atomic32 g_peerPending;
#endif
ThreadsCatch* g_threadsCatches = NULL;
uint32_t g_threadsCatchCount = 0, g_threadsCatchCap = 0;
Value (*g_terminateFn)(Value) = NULL;
fire_atomic32 g_hostPending;
fire_atomic32 g_hostHolds;
HostService* g_hostServices = NULL;
uint32_t g_hostServiceCount = 0, g_hostServiceCap = 0;
uint8_t g_globalJobs = GJ_SAFEPOINTS;
#endif
#endif  /* FIRE_RT_IMPLEMENTATION */

#ifdef FIRE_DEBUG
#include "fire_debug.h"
#endif

/* ---------------------------------------------------------------------------------------------------------------------
 * The questions the runtime asks about a class, answered from the table of class descriptors (g_classDescs, set by the program's fire_init). In the
 * translation unit with the runtime's state; a library of a package for the VM (FIRE_LIBRARY) has no classes and answers them itself (fire_pkg_wrapper.h).
 * --------------------------------------------------------------------------------------------------------------------- */
#if defined(FIRE_RT_IMPLEMENTATION) && !defined(FIRE_LIBRARY) && !defined(__cplusplus)
const FireClassDesc* g_classDescs = NULL;
uint32_t g_classDescCount = 0;
int g_stackTrace = FIRE_TRACE_LINES;
#ifdef FIRE_MODULES
const FirePluginHost* g_pluginHost = NULL;
const void** g_pluginRf = NULL;
uint32_t g_pluginRfCount = 0;
/* the catch types by name: the program's (g_excStatic of them), then those plugins brought (g_excExtra: there are some) */
static const char** g_excNames = NULL;
static uint32_t g_excCount = 0, g_excStatic = 0;
static bool g_excExtra = false;
#endif

FIRE_FN const FireClassDesc* classDescOf(uint32_t cls) { return cls < g_classDescCount ? &g_classDescs[cls] : NULL; }

const char* className(uint32_t cls) {
    const FireClassDesc* d = classDescOf(cls);
    return d ? d->name : "?";
}

void runDestructors(Obj* o) {
    const FireClassDesc* d = classDescOf(o->cls);
    /* (a destructor runs in the middle of something: the main program does not serve its queue in it, as in the VM) */
    if (d && d->destroy) { g_noSyncDepth++; d->destroy(o); g_noSyncDepth--; }
}

int32_t excMessageIndex(uint32_t cls) {
    const FireClassDesc* d = classDescOf(cls);
    return d ? d->messageIndex : -1;
}

bool excMatches(Value exception, int32_t typeId) {
    const FireClassDesc* d;
    const int32_t* t;
    if (typeId == FIRE_EXC_ANY) return true;
    d = classDescOf(asObj(exception)->cls);
#ifdef FIRE_MODULES
    /* a catch type a plugin brought (the program has no id for it): by the name of the class */
    if (d && g_excExtra && typeId >= (int32_t)g_excStatic) return typeId < (int32_t)g_excCount && fireClassIsSub(asObj(exception)->cls, g_excNames[typeId]);
#endif
    if (!d || !d->excTypes) return false;
    for (t = d->excTypes; *t >= 0; t++) if (*t == typeId) return true;
    return false;
}

bool timeObjTicks(Value v, int64_t* ticks) {
    const FireClassDesc* d = classDescOf(asObj(v)->cls);
    Value t;
    if (!d || d->ticksIndex < 0) return false;
    t = objFields(asObj(v))[d->ticksIndex];
    if (t.kind != K_Int) return false;
    *ticks = t.i;
    return true;
}

bool userToString(Value object, OwnList* list, Value* result) {
    const FireClassDesc* d;
    if (FIRE_UNLIKELY(!leafAlive(object))) return false;   /* (a destroyed object: its memory may be gone - the text is "<object>") */
    d = classDescOf(asObj(object)->cls);
    if (!d || !d->toString) return false;
#ifdef FIRE_DEBUG
    FIRE_DBG_NESTED(*result = d->toString(object));
#else
    *result = d->toString(object);
#endif
    adopt(*result, list);
    return true;
}

#ifdef FIRE_MODULES
/* ---- modules (ROADMAP 9): the members of an object by name - the tables of its class and its bases ---- */
static int fireMethodCmp(const char* name, uint32_t argc, const FireMethod* m) {
    int c = strcmp(name, m->name);
    return c != 0 ? c : argc < m->argc ? -1 : argc > m->argc ? 1 : 0;
}

static const FireMethod* fireMethodIn(const FireMembers* t, const char* name, int argc) {
    uint32_t lo = 0, hi = t->nmethods;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        int c = fireMethodCmp(name, (uint32_t)argc, &t->methods[mid]);
        if (c == 0) return &t->methods[mid];
        if (c < 0) hi = mid; else lo = mid + 1;
    }
    return NULL;
}

/* The members plugins add to classes of the program, of its libraries and to base types (`class extends Api.Device` in a plugin, `$string` for
 * `class extends string`): a table per class and plugin, by the name of the class - an object finds them by the names of its chain, after the tables of its
 * descriptor (copied and appended when a plugin is registered: the old array stays for other threads). */
typedef struct FireExtTable { const char* cls; const FireMembers* members; } FireExtTable;
static const FireExtTable* g_extTables = NULL;
static uint32_t g_extCount = 0;

static const FireMethod* fireFindExtMethod(const char* const* isa, const char* name, int argc, uint32_t* k) {
    const FireExtTable* ext = g_extTables;
    uint32_t i, n = g_extCount;
    if (!isa || n == 0) return NULL;
    for (; *isa; isa++)
        for (i = 0; i < n; i++)
            if (strcmp(ext[i].cls, *isa) == 0) {
                const FireMethod* m = fireMethodIn(ext[i].members, name, argc);
                if (m) { *k = ext[i].members->k; return m; }
            }
    return NULL;
}

const FireMethod* fireFindMethod(uint32_t cls, const char* name, int argc, uint32_t* k) {
    const FireClassDesc* d = classDescOf(cls);
    const FireMembers* const* t;
    if (!d) return NULL;
    if (d->members)
        for (t = d->members; *t; t++) {
            const FireMethod* m = fireMethodIn(*t, name, argc);
            if (m) { *k = (*t)->k; return m; }
        }
    return fireFindExtMethod(d->isa, name, argc, k);
}

/* A method of any value by name: of the class of a living object (its tables, then what plugins add), of a base value what plugins add to its type. */
const FireMethod* fireFindValueMethod(Value self, const char* name, int argc, uint32_t* k) {
    static const char* const kStr[] = {"$string", NULL}, * const kChr[] = {"$char", NULL}, * const kInt[] = {"$int", NULL}, * const kFlt[] = {"$float", NULL},
        * const kBool[] = {"$bool", NULL}, * const kArr[] = {"$array", NULL};
    switch (self.kind) {
        case K_Class: return leafAlive(self) ? fireFindMethod(asObj(self)->cls, name, argc, k) : NULL;
        case K_String: return fireFindExtMethod(kStr, name, argc, k);
        case K_Char: return fireFindExtMethod(kChr, name, argc, k);
        case K_Int: return fireFindExtMethod(kInt, name, argc, k);
        case K_Float: return fireFindExtMethod(kFlt, name, argc, k);
        case K_Bool: return fireFindExtMethod(kBool, name, argc, k);
        case K_Array: case K_Buffer: return fireFindExtMethod(kArr, name, argc, k);
        default: return NULL;
    }
}

/* No method `name` with `argc` arguments: a class that has it with other numbers of arguments is an ArgumentException that lists them, otherwise a
 * MissingMemberException (the texts of the VM). */
Value fireNoMethod(Value self, const char* name, int argc) {
    const FireClassDesc* d;
    const FireMembers* const* t;
    uint32_t seen[16], n = 0, i, j;
    char list[160], text[500];
    if (self.kind != K_Class || !leafAlive(self)) return missingMethod(self, name, argc);
    d = classDescOf(asObj(self)->cls);
    if (d && d->members)
        for (t = d->members; *t; t++)
            for (i = 0; i < (*t)->nmethods; i++) {
                if (strcmp((*t)->methods[i].name, name) != 0) continue;
                for (j = 0; j < n && seen[j] != (*t)->methods[i].params; j++) { }
                if (j == n && n < 16) seen[n++] = (*t)->methods[i].params;
            }
    if (n == 0) return missingMethod(self, name, argc);
    for (i = 1; i < n; i++) for (j = i; j > 0 && seen[j - 1] > seen[j]; j--) { uint32_t s = seen[j]; seen[j] = seen[j - 1]; seen[j - 1] = s; }
    list[0] = 0;
    for (i = 0; i < n; i++) snprintf(list + strlen(list), sizeof list - strlen(list), i == 0 ? "%u" : ", %u", (unsigned)seen[i]);
    snprintf(text, sizeof text, "Method '%s' on '%s' has no overload with %d argument(s) (available: %s argument(s)).", name, className(asObj(self)->cls), argc, list);
    return fireError("ArgumentException", text);
}

Value fireCallMethod(Value self, const char* name, int argc, const Value* a, OwnList* list, uint32_t caller) {
    uint32_t k;
    const FireMethod* m = fireFindValueMethod(self, name, argc, &k);
    if (m) return m->fn(k, self, a, list, caller);
    return fireNoMethod(self, name, argc);
}

static const FireField* fireFindField(uint32_t cls, const char* name, uint32_t* k) {
    const FireClassDesc* d = classDescOf(cls);
    const FireMembers* const* t;
    if (!d || !d->members) return NULL;
    for (t = d->members; *t; t++) {
        uint32_t lo = 0, hi = (*t)->nfields;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2;
            int c = strcmp(name, (*t)->fields[mid].name);
            if (c == 0) { *k = (*t)->k; return &(*t)->fields[mid]; }
            if (c < 0) hi = mid; else lo = mid + 1;
        }
    }
    return NULL;
}

/* `obj.name(args)` on an object whose class has no method `name` (with any number of arguments) but a field `name` that holds a lambda: the lambda is called
 * (SPEC 4.2, the VM's OP_CallMethod) - for the dispatcher of a module, which finds the field in the tables of the class's module. false: no such field. */
bool fireCallFieldLambda(Value self, const char* name, int argc, const Value* a, OwnList* list, uint32_t caller, Value* result) {
    const FireClassDesc* d;
    const FireMembers* const* t;
    const FireField* f;
    uint32_t k, i;
    Value v;
    if (self.kind != K_Class || !leafAlive(self)) return false;
    d = classDescOf(asObj(self)->cls);
    if (d && d->members)
        for (t = d->members; *t; t++)
            for (i = 0; i < (*t)->nmethods; i++) if (strcmp((*t)->methods[i].name, name) == 0) return false;
    f = fireFindField(asObj(self)->cls, name, &k);
    if (!f) return false;
    v = f->get(k, self, list, caller);
    if (v.kind != K_Lambda) return false;
    *result = callLamU(v, argc, a, list);
    return true;
}

/* A field of an object (a real field of its class wins, otherwise its property `get_name`), by name like the VM. */
Value fireGetField(Value v, const char* name, OwnList* list, uint32_t caller) {
    uint32_t k;
    const FireField* f;
    const FireMethod* m;
    char accessor[200];
    if (v.kind != K_Class) return missingField(v, name);
    if (!leafAlive(v)) return destroyedError(v);
    f = fireFindField(asObj(v)->cls, name, &k);
    if (f) return f->get(k, v, list, caller);
    snprintf(accessor, sizeof accessor, "get_%s", name);
    m = fireFindMethod(asObj(v)->cls, accessor, 0, &k);
    if (m) { Value r = m->fn(k, v, NULL, list, caller); adopt(r, list); return r; }
    return missingField(v, name);   /* (a property with only `set` too, as in the VM) */
}

void fireSetField(Value v, Value x, const char* name, OwnList* list, uint32_t caller) {
    uint32_t k;
    const FireField* f;
    const FireMethod* m;
    char accessor[200];
    if (v.kind != K_Class) { notObjectAssign(v); return; }
    if (!leafAlive(v)) { destroyedError(v); return; }
    f = fireFindField(asObj(v)->cls, name, &k);
    if (f) { f->set(k, v, x, list, caller); return; }
    snprintf(accessor, sizeof accessor, "set_%s", name);
    m = fireFindMethod(asObj(v)->cls, accessor, 1, &k);
    if (m) { Value r = m->fn(k, v, &x, list, caller); adopt(r, list); return; }
    accessor[0] = 'g';
    if (fireFindMethod(asObj(v)->cls, accessor, 0, &k)) { noSetterError(v, name); return; }
    missingFieldSet(v, name);
}

Value fireFieldPtr(Value v, const char* name) {
    uint32_t k;
    const FireField* f;
    char text[300];
    if (v.kind == K_Class && !leafAlive(v)) return destroyedError(v);
    f = v.kind == K_Class ? fireFindField(asObj(v)->cls, name, &k) : NULL;
    if (f && f->ptr) return f->ptr(k, v);
    snprintf(text, sizeof text, "The address of '%s' cannot be taken (it is a property or does not exist).", name);
    fatal(text);
}

/* `is of`: the class, a class of its chain or an interface of the chain is called `name`. */
bool fireIsOf(uint32_t cls, const char* name) {
    const FireClassDesc* d = classDescOf(cls);
    const char* const* n;
    if (!d) return false;
    if (d->isa) for (n = d->isa; *n; n++) if (strcmp(*n, name) == 0) return true;
    if (d->ifaces) for (n = d->ifaces; *n; n++) if (strcmp(*n, name) == 0) return true;
    return false;
}

/* The class is `name` or derived from it (the access to a protected member). */
bool fireClassIsSub(uint32_t cls, const char* name) {
    const FireClassDesc* d = classDescOf(cls);
    const char* const* n;
    if (!d || !d->isa) return false;
    for (n = d->isa; *n; n++) if (strcmp(*n, name) == 0) return true;
    return false;
}

/* The score of an object of class `cls` for a parameter of class `name` (overloads): `exact` for the class itself, one less per step to a derived class. */
int fireClassScore(uint32_t cls, const char* name, int exact, int none) {
    const FireClassDesc* d = classDescOf(cls);
    int distance = 0;
    const char* const* n;
    if (!d || !d->isa) return none;
    for (n = d->isa; *n; n++, distance++) if (strcmp(*n, name) == 0) return exact - FIRE_OV_STEP * distance;
    return none;
}

const TArg* fireTArgOf(Obj* o, const char* cls, int k) {
    const FireClassDesc* d = o ? classDescOf(o->cls) : NULL;
    return d && d->targOf ? d->targOf(o, cls, k) : NULL;
}

FIRE_RT_FN void fireProbeRawSet(Value obj, const char* name, Value value, OwnList* list, uint32_t caller) { fireSetField(obj, value, name, list, caller); }

/* The old value of a member a probe watches, read for the code that writes it (`caller`: its access is that of the write - a private field of a class of
 * another module, written by that class, is read by it too). */
Value fireProbeRawGet(Value obj, const char* name, OwnList* list, uint32_t caller) {
    uint32_t k;
    const FireField* f = fireFindField(asObj(obj)->cls, name, &k);
    const FireMethod* m;
    char accessor[200];
    if (f && f->index >= 0) return objFields(asObj(obj))[f->index];
    if (f && f->get) { Value r = f->get(k, obj, list, caller); adopt(r, list); return r; }   /* (a packed field: its place is its module's) */
    snprintf(accessor, sizeof accessor, "get_%s", name);
    m = fireFindMethod(asObj(obj)->cls, accessor, 0, &k);
    if (m) { Value r = m->fn(k, obj, NULL, list, caller); adopt(r, list); return r; }
    return Undef();
}

/* ---- fire plugins (see FirePlugin): the checks, then the registration of its classes, catch types, enums and reflection rows ---- */
static const FirePlugin* g_plugins[64];
static Value firePlText(const char* text, OwnList* list) { return newStrFromUtf8((const uint8_t*)text, strlen(text), list); }
static uint32_t g_pluginCount = 0;

static Value firePluginClassNames(const FirePlugin* p, OwnList* list) {
    uint32_t i, n = 0;
    Arr* names;
    for (i = 0; i < p->nclasses; i++) if (strncmp(p->classNames[i], "__", 2) != 0 && p->classNames[i][0] != '$') n++;   /* (not the classes behind its enums, nor `$int` of its `class extends int`) */
    names = allocArr(n, list);
    for (i = 0, n = 0; i < p->nclasses; i++)
        if (strncmp(p->classNames[i], "__", 2) != 0 && p->classNames[i][0] != '$') { Value s = firePlText(p->classNames[i], list); arrItems(names)[n++] = s; retain(s); }
    return ArrV(names);
}

void firePluginShareGlobals(void) {
    uint32_t i;
    for (i = 0; i < g_pluginCount; i++) if (g_plugins[i]->shareGlobals) g_plugins[i]->shareGlobals();
}
const void* firePluginJsonAt(uint32_t cls) {
    uint32_t i, n = g_pluginCount;
    for (i = 0; i < n; i++) {
        const FirePlugin* p = g_plugins[i];
        if (p->jsonAt && cls >= *p->base && cls - *p->base < p->nclasses) return p->jsonAt(cls - *p->base);
    }
    return NULL;
}
int32_t firePluginJsonNamed(const char* name) {
    uint32_t i, n = g_pluginCount;
    for (i = 0; i < n; i++) {
        const FirePlugin* p = g_plugins[i];
        int32_t k = p->jsonNamed ? p->jsonNamed(name) : -1;
        if (k >= 0) return (int32_t)(*p->base + (uint32_t)k);
    }
    return -1;
}
const char* firePluginTArgText(const TArg* t) {
    uint32_t i, n = g_pluginCount;
    for (i = 0; i < n; i++) {
        const char* text = g_plugins[i]->jsonTargText ? g_plugins[i]->jsonTargText(t) : NULL;
        if (text) return text;
    }
    return NULL;
}
const TArg* firePluginTArgFor(const char* text) {
    uint32_t i, n = g_pluginCount;
    for (i = 0; i < n; i++) {
        const TArg* t = g_plugins[i]->jsonTargFor ? g_plugins[i]->jsonTargFor(text) : NULL;
        if (t) return t;
    }
    return NULL;
}

static Value firePluginRefused(const FirePlugin* p, const char* text, OwnList* list) {
    char t[900];
    snprintf(t, sizeof t, "The plugin '%s' cannot be loaded: %s", p->name, text);
    return firePlText(t, list);
}

/* The id of a catch type by its name: the program's, else a new one (excMatches compares it by the name of the class). */
static int32_t firePluginExcId(const char* name) {
    uint32_t i;
    const char** grown;
    for (i = 0; i < g_excCount; i++) if (strcmp(g_excNames[i], name) == 0) return (int32_t)i;
    grown = (const char**)fire_malloc((g_excCount + 1) * sizeof *grown);
    if (!grown) outOfMemory();
    if (g_excCount) memcpy(grown, g_excNames, g_excCount * sizeof *grown);
    grown[g_excCount] = name;
    g_excNames = grown;   /* (the old table stays: another thread may read it) */
    g_excExtra = true;
    return (int32_t)g_excCount++;
}

/* The number of an enum by its name: the program's, else a new one. */
static uint8_t firePluginEnum(const FireEnum* e) {
    uint32_t i;
    FireEnum* grown;
    for (i = 0; i < g_enumCount; i++) if (strcmp(g_enums[i].name, e->name) == 0) return (uint8_t)(i + 1);
    if (g_enumCount >= 255) fatal("too many enums");
    grown = (FireEnum*)fire_malloc((g_enumCount + 1) * sizeof *grown);
    if (!grown) outOfMemory();
    if (g_enumCount) memcpy(grown, g_enums, g_enumCount * sizeof *grown);
    grown[g_enumCount] = *e;
    g_enums = grown;
    return (uint8_t)++g_enumCount;
}

/* Its units: their dimensions by name in the program's places (new ones in free places: false when there are not enough), then each unit the program's with the
 * same dimensions, scale, symbol and offset - a unit with conversion functions only when it is not the plugin's own -, else a new one (with its functions). */
static bool firePluginDims(const FirePlugin* p, int32_t* place, bool apply) {
    uint32_t i;
    int k, next = 0;
    for (i = 0; i < p->ndims; i++) {
        place[i] = -1;
        for (k = 0; k < FIRE_NDIMS; k++) if (g_dimNames[k][0] && strcmp(g_dimNames[k], p->dimNames[i]) == 0) { place[i] = k; break; }
        if (place[i] >= 0) continue;
        while (next < FIRE_NDIMS && g_dimNames[next][0]) next++;
        if (next == FIRE_NDIMS) return false;
        place[i] = next;
        if (apply) { g_dimNames[next] = p->dimNames[i]; g_dimsAdded = true; }
        next++;
    }
    return true;
}
static void firePluginUnits(const FirePlugin* p) {
    int32_t place[FIRE_NDIMS], conv[64];
    uint32_t i, j, k, hostConv = 0;
    if (p->nunits <= 1 && p->ntext == 0) return;
    firePluginDims(p, place, true);
    for (i = 0; i < g_udCount; i++) {
        if (g_ud[i].conv >= 0 && (uint32_t)g_ud[i].conv + 1 > hostConv) hostConv = (uint32_t)g_ud[i].conv + 1;
        if (g_ud[i].ulconv >= 0 && (uint32_t)g_ud[i].ulconv + 1 > hostConv) hostConv = (uint32_t)g_ud[i].ulconv + 1;
    }
    for (k = 0; k < p->nconv && k < 64; k++) conv[k] = -1;
    p->unitMap[0] = 0;
    for (k = 1; k < p->nunits; k++) {
        const UnitInit* u = &p->units[k];
        int32_t dims[FIRE_NDIMS];
        bool own = (u->conv >= 0 && p->convOwn[u->conv]) || (u->ulconv >= 0 && p->convOwn[u->ulconv]);
        uint32_t found = 0;
        memset(dims, 0, sizeof dims);
        for (j = 0; j < p->ndims; j++) dims[place[j]] = u->dims[j];
        if (!own)
            for (i = 1; i < g_udCount && !found; i++) {
                const UnitDef* e = &g_ud[i];
                if (e->scale == u->scale && e->offset == u->offset && (e->conv >= 0) == (u->conv >= 0) && (e->ulconv >= 0) == (u->ulconv >= 0) && memcmp(e->dims, dims, sizeof dims) == 0
                    && ((e->display == NULL) == (u->display == NULL)) && (!u->display || strcmp(e->display, u->display) == 0)) found = i;
            }
        if (!found) {
            /* (a new unit: its conversion functions get the next numbers of the program) */
            int32_t c[2];
            int32_t from[2];
            int n;
            from[0] = u->conv; from[1] = u->ulconv;
            for (n = 0; n < 2; n++) {
                c[n] = -1;
                if (from[n] < 0 || (uint32_t)from[n] >= p->nconv || from[n] >= 64) continue;
                if (conv[from[n]] < 0) {
                    UnitConvFn* to = (UnitConvFn*)fire_malloc((hostConv + 1) * sizeof *to);
                    UnitConvFn* back = (UnitConvFn*)fire_malloc((hostConv + 1) * sizeof *back);
                    if (!to || !back) outOfMemory();
                    if (hostConv) { memcpy(to, g_unitTo, hostConv * sizeof *to); memcpy(back, g_unitFrom, hostConv * sizeof *back); }
                    to[hostConv] = p->convTo[from[n]];
                    back[hostConv] = p->convFrom[from[n]];
                    g_unitTo = to;   /* (the old tables stay: another thread may read them) */
                    g_unitFrom = back;
                    conv[from[n]] = (int32_t)hostConv++;
                }
                c[n] = conv[from[n]];
            }
            found = unitAppend(dims, u->scale, u->display, u->offset, c[0], c[1]);
        }
        p->unitMap[k] = (uint16_t)found;
    }
    /* the units a text may name: those of the plugin the program does not know by that symbol */
    if (p->ntext) {
        TextUnit* text = (TextUnit*)fire_malloc((g_textUnitCount + p->ntext) * sizeof *text);
        uint32_t n = g_textUnitCount;
        if (!text) outOfMemory();
        if (n) memcpy(text, g_textUnits, n * sizeof *text);
        for (k = 0; k < p->ntext; k++) {
            for (i = 0; i < g_textUnitCount && strcmp(g_textUnits[i].symbol, p->textUnits[k].symbol) != 0; i++) { }
            if (i < g_textUnitCount) continue;
            text[n] = p->textUnits[k];
            text[n].unit = p->unitMap[p->textUnits[k].unit];
            n++;
        }
        g_textUnits = text;
        g_textUnitCount = n;
    }
}

static Value fireRegisterPluginHeld(const FirePlugin* p, OwnList* list, bool* fresh) {
    uint32_t i, j, base;
    int32_t places[FIRE_NDIMS];
    FireClassDesc* rows;
    char t[600];
    for (i = 0; i < g_pluginCount; i++) if (g_plugins[i] == p) return firePluginClassNames(p, list);   /* (loaded before) */
    if (p->format != FIRE_PLUGIN_FORMAT) return firePlText("The library is a fire plugin of another version of fire: build it again.", list);
    if (p->level > FIRE_FEATURE_LEVEL) {
        snprintf(t, sizeof t, "it needs fire feature level %u; this program supports up to %u - build the program again with the fire that built the plugin.", (unsigned)p->level, (unsigned)FIRE_FEATURE_LEVEL);
        return firePluginRefused(p, t, list);
    }
    if (!g_pluginHost) return firePluginRefused(p, "this program cannot load fire plugins - build it with linkage \"shared\".", list);
    for (i = 0; i < p->ndeps; i++) {
        const char* has = g_pluginHost->moduleAbi(p->depNames[i]);
        if (!has) { snprintf(t, sizeof t, "it needs the module '%s', which this program does not have.", p->depNames[i]); return firePluginRefused(p, t, list); }
        if (strcmp(has, p->depAbis[i]) != 0) {
            snprintf(t, sizeof t, "it was built against another interface of the module '%s' (%.14s, the program has %.14s) - build it again against the libraries of this program.", p->depNames[i], p->depAbis[i], has);
            return firePluginRefused(p, t, list);
        }
    }
    if (strcmp(p->head, g_pluginHost->head) != 0) {
        snprintf(t, sizeof t, "it was built for another configuration of the runtime (%.12s, the program has %.12s: other switches, target or version of fire) - build it for this program (--host).", p->head, g_pluginHost->head);
        return firePluginRefused(p, t, list);
    }
    for (i = 0; i < g_pluginCount; i++)
        if (strcmp(g_plugins[i]->name, p->name) == 0) return firePluginRefused(p, "another plugin of that name is loaded already.", list);
    for (i = 0; i < p->nclasses; i++)
        for (j = 0; j < g_classDescCount && p->classNames[i][0] != '$'; j++)
            if (strcmp(g_classDescs[j].name, p->classNames[i]) == 0) { snprintf(t, sizeof t, "the program has a class '%s' already.", p->classNames[i]); return firePluginRefused(p, t, list); }
    if (g_pluginCount >= sizeof g_plugins / sizeof g_plugins[0]) return firePluginRefused(p, "too many plugins.", list);
    if (p->ndims > FIRE_NDIMS || !firePluginDims(p, places, false)) {
        snprintf(t, sizeof t, "its units need more dimensions than the program has room for (%d in all with linkage \"shared\").", FIRE_NDIMS);
        return firePluginRefused(p, t, list);
    }
    if (p->nconv > 64) return firePluginRefused(p, "it has more than 64 units with conversion functions.", list);
    /* what it adds to classes it does not declare: nothing they have (the classes by name - of the program, of libraries, of another plugin) */
    for (i = 0; i < p->nexts; i++) {
        const FireMembers* tab = p->extTables[i];
        for (j = 0; j < tab->nmethods; j++) {
            const FireMethod* m = &tab->methods[j];
            uint32_t c, k, e;
            bool has = false;
            for (c = 0; c < g_classDescCount && !has; c++)
                if (strcmp(g_classDescs[c].name, p->extClasses[i]) == 0) has = fireFindMethod(c, m->name, (int)m->argc, &k) != NULL;
            for (e = 0; e < g_extCount && !has; e++) has = strcmp(g_extTables[e].cls, p->extClasses[i]) == 0 && fireMethodIn(g_extTables[e].members, m->name, (int)m->argc) != NULL;
            if (has) {
                snprintf(t, sizeof t, "it adds the method '%s' (%u arguments) to '%s', which has it already (another plugin added it, or the class of the program has it).",
                    m->name, (unsigned)m->argc, p->extClasses[i][0] == '$' ? p->extClasses[i] + 1 : p->extClasses[i]);
                return firePluginRefused(p, t, list);
            }
        }
    }
    if (p->link) {
        const char* missing = g_pluginHost->find ? p->link(g_pluginHost->find) : "fire_hostFind";
        if (missing && strncmp(missing, "fire_cn_", 8) == 0) { snprintf(t, sizeof t, FIRE_PLUGIN_CNATIVE, (int)strlen(missing + 8), missing + 8); return firePluginRefused(p, t, list); }
        if (missing) { snprintf(t, sizeof t, "it needs '%s', which the program does not have.", missing); return firePluginRefused(p, t, list); }
    }
    /* its units: the program's numbers (new ones for those it does not have) */
    firePluginUnits(p);
    if (!g_excNames) {
        g_excNames = (const char**)g_pluginHost->excNames;
        g_excCount = g_excStatic = g_pluginHost->nexc;
    }
    /* the catch types and enums of its code: the program's numbers (new ones for those it does not have) */
    for (i = 0; i < p->nexc; i++) p->excMap[i] = firePluginExcId(p->excNames[i]);
    p->enumMap[0] = 0;
    for (i = 0; i < p->nenums; i++) p->enumMap[i + 1] = firePluginEnum(&p->enums[i]);
    /* its arrays of a class: the program's entry of the same name, a new one for what the program does not have (the table copied - it is the program's) */
    if (p->narr > 0) {
        ArrClass* t = (ArrClass*)fire_malloc((g_arrClassCount + p->narr) * sizeof(ArrClass));
        uint32_t n = g_arrClassCount, k, j;
        if (!t) outOfMemory();
        if (n > 0) memcpy(t, g_arrClasses, n * sizeof(ArrClass));
        p->arrMap[0] = 0;
        for (k = 0; k < p->narr; k++) {
            for (j = 0; j < n && strcmp(t[j].display, p->arrClasses[k].display) != 0; j++) { }
            if (j == n) t[n++] = p->arrClasses[k];
            p->arrMap[k + 1] = j + 1;
        }
        g_arrClasses = t;
        g_arrClassCount = n;
    }
    /* its classes: the next ids */
    base = g_classDescCount;
    rows = (FireClassDesc*)fire_calloc(base + p->nclasses + 1, sizeof *rows);
    if (!rows) outOfMemory();
    if (base) memcpy(rows, g_classDescs, base * sizeof *rows);
    *p->base = base;
    p->fillClasses(rows + base);
    for (i = 0; i < p->nclasses; i++) {
        /* the catch types of the program an object of the class is (by the names of its chain) */
        int32_t* types = (int32_t*)fire_malloc((g_excStatic + 1) * sizeof *types);
        uint32_t n = 0;
        const char* const* c;
        if (!types) outOfMemory();
        for (j = 1; j < g_excStatic; j++)
            for (c = rows[base + i].isa; c && *c; c++) if (strcmp(*c, g_excNames[j]) == 0) { types[n++] = (int32_t)j; break; }
        types[n] = -1;
        rows[base + i].excTypes = types;
    }
    g_classDescs = rows;   /* (the old table stays: another thread may read it) */
    g_classDescCount = base + p->nclasses;
    if (p->rfRows) {
        const void** rf = (const void**)fire_malloc((g_pluginRfCount + p->nclasses) * sizeof *rf);
        if (!rf) outOfMemory();
        if (g_pluginRfCount) memcpy(rf, g_pluginRf, g_pluginRfCount * sizeof *rf);
        for (i = 0; i < p->nclasses; i++) rf[g_pluginRfCount + i] = p->rfRows[i];
        g_pluginRf = rf;
        g_pluginRfCount += p->nclasses;
    }
    if (p->nexts) {
        FireExtTable* ext = (FireExtTable*)fire_malloc((g_extCount + p->nexts) * sizeof *ext);
        if (!ext) outOfMemory();
        if (g_extCount) memcpy(ext, g_extTables, g_extCount * sizeof *ext);
        for (i = 0; i < p->nexts; i++) { ext[g_extCount + i].cls = p->extClasses[i]; ext[g_extCount + i].members = p->extTables[i]; }
        g_extTables = ext;   /* (the old array stays: another thread may read it) */
        g_extCount += p->nexts;
    }
    g_plugins[g_pluginCount++] = p;
#ifdef FIRE_DEBUG
    fire_dbgPlugin(p);   /* (its sources get their indexes and the debugger hears of them before its first line runs) */
#endif
    *fresh = true;
    return firePluginClassNames(p, list);
}
/* (lib.Unload() destroyed its scope: a Load runs its init again - docs/spec/PLUGINS.md) */
static bool g_pluginUnloaded[64];
#ifdef FIRE_THREADS
/* (its init runs - on the thread whose g_isThread lives at g_pluginIniter: another Library.Load of it waits until its static fields are set, as in the VMs) */
static fire_atomic32 g_pluginIniting[64];
static const void* g_pluginIniter[64];
static bool firePluginInited(void* ctx) { return fire_atomic_loadAcquire((fire_atomic32*)ctx) == 0; }
/* (another thread runs its init right now: this one waits for it, serving the sections and jobs of the threads meanwhile - not its own init that loads it
 * again) */
static void firePluginWaitInit(uint32_t at) {
    if (!firePluginInited(&g_pluginIniting[at]) && g_pluginIniter[at] != (const void*)&g_isThread)
        (void)(g_isThread ? blockUntil(firePluginInited, &g_pluginIniting[at], true, 0) : blockUntilServing(firePluginInited, &g_pluginIniting[at], true, 0));
}
#endif
/* (without the GIL one thread registers at a time - g_pluginM; what the plugin runs first, its init, runs after, outside the lock: it is fire code) */
Value fireRegisterPlugin(const FirePlugin* p, OwnList* list) {
    bool fresh = false, run;
    Value r;
    uint32_t at = 0;
#ifdef FIRE_NO_GIL
    fire_mutex_lock(&g_pluginM);
#endif
    r = fireRegisterPluginHeld(p, list, &fresh);
    while (at < g_pluginCount && g_plugins[at] != p) at++;
#ifdef FIRE_THREADS
    if (!fresh && at < g_pluginCount) {
#ifdef FIRE_NO_GIL
        fire_mutex_unlock(&g_pluginM);
#endif
        firePluginWaitInit(at);
#ifdef FIRE_NO_GIL
        fire_mutex_lock(&g_pluginM);
#endif
    }
#endif
    /* (registered now, or loaded again after lib.Unload(): its init runs) */
    run = fresh || (at < g_pluginCount && g_pluginUnloaded[at]);
    if (run && at < g_pluginCount) g_pluginUnloaded[at] = false;
#ifdef FIRE_THREADS
    if (run && at < g_pluginCount) { g_pluginIniter[at] = (const void*)&g_isThread; fire_atomic_storeRelease(&g_pluginIniting[at], 1); }
#endif
#ifdef FIRE_NO_GIL
    fire_mutex_unlock(&g_pluginM);
#endif
    if (run && p->init) p->init();
#ifdef FIRE_THREADS
    /* (registered after the first `fire`: what its static initialisers made is shared at once - before, the program's fire_shareGlobals shares it) */
    if (run && g_domainOn && p->shareGlobals) p->shareGlobals();
    if (run && at < g_pluginCount) fire_atomic_storeRelease(&g_pluginIniting[at], 0);
#endif
    return r;
}
/* `__LibCall(8, handle)`: lib.Unload() of a fire plugin - its own scope is destroyed (its destructors run), its static fields are undefined, its code stays
 * (docs/spec/PLUGINS.md); undefined, or a string: why not. */
FIRE_RT_FN Value firePluginUnload(const FirePlugin* p, OwnList* list) {
    uint32_t at = 0;
    while (at < g_pluginCount && g_plugins[at] != p) at++;
    if (at >= g_pluginCount || g_pluginUnloaded[at]) return Undef();
#ifdef FIRE_THREADS
    firePluginWaitInit(at);
#endif
    if (g_pluginUnloaded[at]) return Undef();
    g_pluginUnloaded[at] = true;
    if (p->unload) {
#ifdef FIRE_THREADS
        bool ss = sectionScopeEnter(g_isThread);   /* (the threads see its scope whole or gone) */
        p->unload();
        sectionScopeExit(ss);
#else
        p->unload();
#endif
    }
    (void)list;
    return Undef();
}
/* The end of a program that loads plugins, after its global scope: the scopes of the plugins in the order they were registered. */
FIRE_RT_FN void firePluginsEnd(void) {
    uint32_t i;
    for (i = 0; i < g_pluginCount; i++)
        if (!g_pluginUnloaded[i]) { g_pluginUnloaded[i] = true; if (g_plugins[i]->unload) g_plugins[i]->unload(); }
}
#endif
#endif


/* The generated code passes a Value it only reads by its address (a variable or a slot): on a 16-bit machine a Value by value is a copy of 16 bytes at every call site;
 * where the compiler inlines these the code is the same as with the Value. */
FIRE_FN bool leafAliveP(const Value* v) { return leafAlive(*v); }
FIRE_FN Value destroyedErrorP(const Value* v) { return destroyedError(*v); }
FIRE_ALWAYS_INLINE FIRE_FN void retainP(const Value* v) { retainQ(*v); }
FIRE_ALWAYS_INLINE FIRE_FN void releaseP(const Value* v) { releaseQ(*v); }
FIRE_FN bool truthyP(const Value* v) { return truthy(*v); }
/* (the macro of FIRE_UNOPT_MACROS: the bool before the call - the rest is truthy. The function stays the call: with the test in it gcc -O2 inlines otherwise, in
 * the list benchmark 5 % more instructions) */
#define FIRE_TRUTHYP_(pv) (FIRE_LIKELY((pv)->kind == K_Bool) ? (pv)->i != 0 : truthy(*(pv)))
FIRE_FN Obj* objAtP(const Value* v) { return objAt(*v); }
#ifdef FIRE_UNOPT_MACROS
#define objAtP(pv) objAt(*(pv))
#endif
/* (the cheap tests in front of the calls that only matter for a value with a header: an int, a float, a bool, a char or `undefined` is no owner's business - what the
 * generated code does after almost every expression, and on plain numbers nearly always) */
#define FIRE_OWNKIND(k) ((0xC60u >> (k)) & 1u)   /* K_Class, K_Lambda, K_Array, K_Buffer: what ownedOf can give a header for */
#define FIRE_ADOPTP_(pv, list) ((FIRE_OWNKIND((pv)->kind) || isRef(*(pv))) ? adopt(*(pv), list) : (void)0)
FIRE_ALWAYS_INLINE FIRE_FN void adoptP(const Value* v, OwnList* list) { FIRE_ADOPTP_(v, list); }
FIRE_FN void ctorEndP(const Value* o) { ctorEnd(*o); }
FIRE_FN bool recFieldOk(Value v) {
    switch (v.kind) {
        case K_Class: return !leafAlive(v) || recordDesc(v) != NULL;
        case K_Array: case K_Buffer: return false;
        case K_Lambda: return lamOf(v)->ncaps == 0;
        default: return true;
    }
}
/* (the hash of a field of a record: a record by its content) */
FIRE_FN int64_t recFieldHash(Value v) { return keyHash(v); }
#define FIRE_HOISTFROMP_(pv, from, to) (FIRE_OWNKIND((pv)->kind) ? hoistFrom(*(pv), from, to) : (void)0)
FIRE_ALWAYS_INLINE FIRE_FN void hoistFromP(const Value* v, OwnList* from, OwnList* to) { FIRE_HOISTFROMP_(v, from, to); }
FIRE_FN void transferTreeP(const Value* v, OwnList* const* lists, int n) { transferTree(*v, lists, n); }
FIRE_FN void finishArgsP(const Value* result, OwnList* al) { finishArgs(*result, al); }
#define FIRE_CLAIMTOLISTP_(pv, from, to) (FIRE_OWNKIND((pv)->kind) ? claimToList(*(pv), from, to) : (void)0)
FIRE_ALWAYS_INLINE FIRE_FN void claimToListP(const Value* v, OwnList* from, OwnList* to) { FIRE_CLAIMTOLISTP_(v, from, to); }

/* ---------------------------------------------------------------------------------------------------------------------
 * The crash report of a program with a window (docs/spec/STACKTRACE.md section 15; fire_crashWindowed, fire_crashOffer above). A program with a window has
 * no console: when it ends with an unhandled exception, a run-time error or a crash, the report still goes to stderr as before, and then
 *  * Windows: a message box (MessageBoxW, user32 loaded at that moment - no library on the link line) says what happened (the first line of the report) and
 *    asks "Save the crash report?"; Yes writes `crash-<date>_<time>.txt` and a second box says where. The boxes run on a thread of their own (a stack of
 *    their own after a stack overflow; the crashing thread waits). When no box appears within 15 s (the crash holds the loader lock or the heap's lock), the
 *    crashing thread writes the file itself and ends the process.
 *  * Linux and the BSDs (zenity or kdialog, when stderr is no terminal and there is a display) and macOS (osascript): the file is written first, then
 *    /bin/sh runs the dialog in a process of its own (posix_spawn, without waiting for it): "Don't save" removes the file again, "Save" says where it is.
 *    The program ends at once - the dialog lives on. Without a dialog the file stays, and stderr says where.
 * FIRE_CRASH_DIALOG: 0/off - nothing of this; save - the file without asking (all systems). The folder: FIRE_CRASH_DIR, the program's own (not inside a
 * bundle of macOS), Documents, Desktop (the home folder), the temporary folder - the first where the file can be created.
 * What is safe where: everything the crash path does uses static buffers - no allocator, no stdio (both may be what crashed); the paths, the name, the tool,
 * the offset of the local time are found when the program starts (fire_crashWindowed). POSIX: open/write/close/isatty/time are async-signal-safe;
 * posix_spawn (no attributes, no file actions: no allocation; glibc uses clone(CLONE_VFORK), no atfork handlers) is not listed as safe but takes no lock
 * of the process. Windows: CreateFileW/WriteFile/CreateThread from the vectored handler; the thread loads user32 and shows the boxes. A fault inside all
 * this ends the process at once (g_crashStage 4).
 * --------------------------------------------------------------------------------------------------------------------- */
#if defined(FIRE_RT_IMPLEMENTATION) && !defined(FIRE_LIBRARY) && !defined(__cplusplus)
#if (defined(_WIN32) || defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)) \
    && !defined(__EMSCRIPTEN__) && !defined(ESP_PLATFORM) && !defined(FIRE_NO_CRASH_DIALOG)
#define FIRE_CRASH_UI 1
#endif
#ifdef FIRE_CRASH_UI
#if defined(_WIN32)
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <crt_externs.h>
#endif
#endif
#define FIRE_CRASH_DIRS 6
static volatile int g_crashUi = 0;            /* 0: no message (a console program, FIRE_CRASH_DIALOG=0), 1: ask, 2: save without asking */
static char g_crashName[256];                 /* the program's name: the title of the message */
static char g_crashAbout[256];                /* "native, target linux, version 1.2.0.0" ("": not known) */
static char g_crashExe[2048];                 /* the path of the executable (UTF-8) */
static char g_crashKept[32768];               /* the report of a crash of the guards as it went to stderr (fire_crashKeep) */
static volatile size_t g_crashKeptLen = 0;
static char g_crashHead[3072];                /* the head of the file: program, time, Fire */
static char g_crashFirst[700];                /* the first line of the report */
static char g_crashTitle[400];                /* the title of the message */
static char g_crashText[2400];                /* the text of the message, then what goes to stderr after the report */
static char g_crashPath[2400];                /* the file that was written (UTF-8) */
static int g_crashTime[6];                    /* the local time of the end: year, month, day, hour, minute, second */
/* (text into a buffer of `cap` bytes from `at`: what fits, always ended by 0) */
static size_t fire_cuCat(char* out, size_t at, size_t cap, const char* s) {
    while (s && *s && at + 1 < cap) out[at++] = *s++;
    out[at] = 0;
    return at;
}
static size_t fire_cuNum(char* out, size_t at, size_t cap, long v, int width) {
    char tmp[24];
    int n = 0;
    unsigned long u = v < 0 ? 0ul : (unsigned long)v;
    do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u != 0 || n < width);
    while (n > 0 && at + 1 < cap) out[at++] = tmp[--n];
    out[at] = 0;
    return at;
}
static void fire_cuErr(const char* s) {
    size_t n = strlen(s);
#if defined(_WIN32)
    DWORD written;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), s, (DWORD)n, &written, NULL);
#else
    while (n > 0) {
        ssize_t w = write(2, s, n);
        if (w <= 0) break;
        s += w;
        n -= (size_t)w;
    }
#endif
}
/* (the report of a crash of the guards, kept as it is written: fire_crashPut) */
static inline void fire_crashKeep(const char* text, size_t n) {
    size_t at = g_crashKeptLen;
    if (!g_crashUi) return;
    if (n > sizeof g_crashKept - 1 - at) n = sizeof g_crashKept - 1 - at;
    memcpy(g_crashKept + at, text, n);
    g_crashKept[at + n] = 0;
    g_crashKeptLen = at + n;
}
/* `crash-2026-12-09_14-03-22` (k > 1: `-k` after it) */
static size_t fire_crashStem(char* out, size_t at, size_t cap, int k) {
    at = fire_cuCat(out, at, cap, "crash-");
    at = fire_cuNum(out, at, cap, g_crashTime[0], 4); at = fire_cuCat(out, at, cap, "-");
    at = fire_cuNum(out, at, cap, g_crashTime[1], 2); at = fire_cuCat(out, at, cap, "-");
    at = fire_cuNum(out, at, cap, g_crashTime[2], 2); at = fire_cuCat(out, at, cap, "_");
    at = fire_cuNum(out, at, cap, g_crashTime[3], 2); at = fire_cuCat(out, at, cap, "-");
    at = fire_cuNum(out, at, cap, g_crashTime[4], 2); at = fire_cuCat(out, at, cap, "-");
    at = fire_cuNum(out, at, cap, g_crashTime[5], 2);
    if (k > 1) { at = fire_cuCat(out, at, cap, "-"); at = fire_cuNum(out, at, cap, k, 1); }
    return fire_cuCat(out, at, cap, ".txt");
}
/* The head of the file: "Crash report of spark\nProgram: /opt/spark/spark\nTime: 2026-12-09 14:03:22\nFire: native, target linux\n\n" */
static void fire_crashMakeHead(void) {
    size_t at = 0, cap = sizeof g_crashHead;
    at = fire_cuCat(g_crashHead, at, cap, "Crash report of ");
    at = fire_cuCat(g_crashHead, at, cap, g_crashName);
    at = fire_cuCat(g_crashHead, at, cap, "\nProgram: ");
    at = fire_cuCat(g_crashHead, at, cap, g_crashExe[0] ? g_crashExe : "(not known)");
    at = fire_cuCat(g_crashHead, at, cap, "\nTime: ");
    at = fire_cuNum(g_crashHead, at, cap, g_crashTime[0], 4); at = fire_cuCat(g_crashHead, at, cap, "-");
    at = fire_cuNum(g_crashHead, at, cap, g_crashTime[1], 2); at = fire_cuCat(g_crashHead, at, cap, "-");
    at = fire_cuNum(g_crashHead, at, cap, g_crashTime[2], 2); at = fire_cuCat(g_crashHead, at, cap, " ");
    at = fire_cuNum(g_crashHead, at, cap, g_crashTime[3], 2); at = fire_cuCat(g_crashHead, at, cap, ":");
    at = fire_cuNum(g_crashHead, at, cap, g_crashTime[4], 2); at = fire_cuCat(g_crashHead, at, cap, ":");
    at = fire_cuNum(g_crashHead, at, cap, g_crashTime[5], 2);
    if (g_crashAbout[0]) { at = fire_cuCat(g_crashHead, at, cap, "\nFire: "); at = fire_cuCat(g_crashHead, at, cap, g_crashAbout); }
    fire_cuCat(g_crashHead, at, cap, "\n\n");
}
/* The title and the text of the message: "spark - error", "spark stopped because of an error:\n\n<first line>\n\nSave the crash report?" */
static void fire_crashMakeMessage(void) {
    size_t at;
    at = fire_cuCat(g_crashTitle, 0, sizeof g_crashTitle, g_crashName);
    fire_cuCat(g_crashTitle, at, sizeof g_crashTitle, " - error");
    at = fire_cuCat(g_crashText, 0, sizeof g_crashText, g_crashName);
    at = fire_cuCat(g_crashText, at, sizeof g_crashText, " stopped because of an error:\n\n");
    at = fire_cuCat(g_crashText, at, sizeof g_crashText, g_crashFirst);
    fire_cuCat(g_crashText, at, sizeof g_crashText, "\n\nSave the crash report?");
}
/* The name of the program from its path: the last part, without .exe */
static void fire_crashNameOf(const char* path) {
    const char* base = path;
    const char* c;
    size_t n;
    for (c = path; *c; c++) if (*c == '/' || *c == '\\') base = c + 1;
    n = fire_cuCat(g_crashName, 0, sizeof g_crashName, *base ? base : "The program");
    if (n > 4 && (strcmp(g_crashName + n - 4, ".exe") == 0 || strcmp(g_crashName + n - 4, ".EXE") == 0)) g_crashName[n - 4] = 0;
}
static int fire_crashMode(void) {
    const char* mode = getenv("FIRE_CRASH_DIALOG");
    if (!mode || !*mode) return 1;
    if (strcmp(mode, "0") == 0 || strcmp(mode, "off") == 0 || strcmp(mode, "no") == 0 || strcmp(mode, "false") == 0) return 0;
    if (strcmp(mode, "save") == 0) return 2;
    return 1;
}
#if defined(_WIN32)
/* ---- Windows: the folders and the file in UTF-16, the message boxes on a thread of their own ---- */
static wchar_t g_crashDirsW[FIRE_CRASH_DIRS][1024];
static int g_crashDirCount = 0;
static wchar_t g_crashPathW[1200];
static wchar_t g_crashTitleW[400], g_crashTextW[2400];
static const char* g_crashFirstArg;
static const char* g_crashRestArg;
static volatile LONG g_crashOwner;    /* who writes the file: 0 not decided, 1 the thread of the message (the user said yes), 2 the crashing thread (it gave up) */
static volatile LONG g_crashLoaded;   /* the thread of the message has user32 */
static volatile LONG g_crashResult;   /* 1 saved, 2 the user did not want it, 3 it could not be saved */
typedef int (WINAPI* FireCrashBox)(HWND, LPCWSTR, LPCWSTR, UINT);
typedef BOOL (WINAPI* FireCrashEnum)(DWORD, WNDENUMPROC, LPARAM);
static FireCrashEnum g_crashEnum;
static void fire_crashAddDirW(const wchar_t* a, const wchar_t* b) {
    size_t n, m;
    if (!a || !*a || g_crashDirCount >= FIRE_CRASH_DIRS) return;
    n = wcslen(a);
    m = b ? wcslen(b) : 0;
    if (n + m + 2 >= 1024) return;
    memcpy(g_crashDirsW[g_crashDirCount], a, n * sizeof(wchar_t));
    while (n > 0 && (a[n - 1] == L'\\' || a[n - 1] == L'/')) n--;
    if (b) { g_crashDirsW[g_crashDirCount][n++] = L'\\'; memcpy(g_crashDirsW[g_crashDirCount] + n, b, m * sizeof(wchar_t)); n += m; }
    g_crashDirsW[g_crashDirCount][n] = 0;
    g_crashDirCount++;
}
static void fire_crashSetupDirs(void) {
    wchar_t buf[1024];
    DWORD n;
    g_crashDirCount = 0;
    n = GetEnvironmentVariableW(L"FIRE_CRASH_DIR", buf, 1024);
    if (n > 0 && n < 1024) fire_crashAddDirW(buf, NULL);
    n = GetModuleFileNameW(NULL, buf, 1024);
    if (n > 0 && n < 1024) {
        wchar_t* slash = NULL;
        wchar_t* c;
        WideCharToMultiByte(CP_UTF8, 0, buf, -1, g_crashExe, (int)sizeof g_crashExe, NULL, NULL);
        for (c = buf; *c; c++) if (*c == L'\\' || *c == L'/') slash = c;
        if (slash) { *slash = 0; fire_crashAddDirW(buf, NULL); }
    }
    n = GetEnvironmentVariableW(L"USERPROFILE", buf, 1024);
    if (n > 0 && n < 1024) { fire_crashAddDirW(buf, L"Documents"); fire_crashAddDirW(buf, L"Desktop"); }
    n = GetTempPathW(1024, buf);
    if (n > 0 && n < 1024) fire_crashAddDirW(buf, NULL);
}
static void fire_crashLocalTime(void) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    g_crashTime[0] = st.wYear; g_crashTime[1] = st.wMonth; g_crashTime[2] = st.wDay;
    g_crashTime[3] = st.wHour; g_crashTime[4] = st.wMinute; g_crashTime[5] = st.wSecond;
}
static void fire_crashWriteW(HANDLE h, const char* s, size_t n) {
    DWORD written;
    while (n > 0) {
        DWORD part = n > 65536 ? 65536 : (DWORD)n;
        if (!WriteFile(h, s, part, &written, NULL) || written == 0) return;
        s += written;
        n -= written;
    }
}
/* The file: in the first folder where it can be created (true: written, g_crashPath says where). */
static bool fire_crashSave(void) {
    int d, k;
    const char* first = g_crashFirstArg ? g_crashFirstArg : "";
    for (d = 0; d < g_crashDirCount; d++)
        for (k = 1; k < 100; k++) {
            char stem[64];
            size_t n = wcslen(g_crashDirsW[d]), i, sn;
            HANDLE h;
            fire_crashStem(stem, 0, sizeof stem, k);
            sn = strlen(stem);
            if (n + sn + 2 >= sizeof g_crashPathW / sizeof g_crashPathW[0]) break;
            memcpy(g_crashPathW, g_crashDirsW[d], n * sizeof(wchar_t));
            g_crashPathW[n++] = L'\\';
            for (i = 0; i < sn; i++) g_crashPathW[n++] = (wchar_t)(unsigned char)stem[i];
            g_crashPathW[n] = 0;
            h = CreateFileW(g_crashPathW, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (h == INVALID_HANDLE_VALUE) {
                DWORD e = GetLastError();
                if (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS) continue;
                break;
            }
            fire_crashWriteW(h, g_crashHead, strlen(g_crashHead));
            fire_crashWriteW(h, first, strlen(first));
            if (!*first || first[strlen(first) - 1] != '\n') fire_crashWriteW(h, "\n", 1);
            if (g_crashRestArg) fire_crashWriteW(h, g_crashRestArg, strlen(g_crashRestArg));
            CloseHandle(h);
            if (!WideCharToMultiByte(CP_UTF8, 0, g_crashPathW, -1, g_crashPath, (int)sizeof g_crashPath, NULL, NULL)) g_crashPath[0] = 0;
            return true;
        }
    g_crashPath[0] = 0;
    return false;
}
static BOOL CALLBACK fire_crashSeen(HWND w, LPARAM seen) { (void)w; *(volatile int*)seen = 1; return FALSE; }
/* The thread of the message: "Save the crash report?" - Yes writes it and says where. */
static DWORD WINAPI fire_crashDialog(LPVOID arg) {
    HMODULE user32 = LoadLibraryW(L"user32.dll");
    FireCrashBox box = user32 ? (FireCrashBox)(void*)GetProcAddress(user32, "MessageBoxW") : NULL;
    (void)arg;
    if (!box) return 1;
    g_crashEnum = (FireCrashEnum)(void*)GetProcAddress(user32, "EnumThreadWindows");
    InterlockedExchange(&g_crashLoaded, 1);
    if (box(NULL, g_crashTextW, g_crashTitleW, MB_YESNO | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST) != IDYES) { InterlockedExchange(&g_crashResult, 2); return 0; }
    if (InterlockedCompareExchange(&g_crashOwner, 1, 0) != 0) return 0;   /* (the crashing thread gave up waiting: it writes the file) */
    if (fire_crashSave()) {
        static wchar_t done[1400];
        size_t n;
        static const wchar_t lead[] = L"The crash report was saved to:\n\n";
        n = wcslen(lead);
        memcpy(done, lead, n * sizeof(wchar_t));
        if (n + wcslen(g_crashPathW) + 1 < sizeof done / sizeof done[0]) memcpy(done + n, g_crashPathW, (wcslen(g_crashPathW) + 1) * sizeof(wchar_t));
        else done[n] = 0;
        InterlockedExchange(&g_crashResult, 1);
        box(NULL, done, g_crashTitleW, MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);
    } else {
        InterlockedExchange(&g_crashResult, 3);
        box(NULL, L"The crash report could not be saved: no folder could be written (the program's, Documents, Desktop, the temporary folder).",
            g_crashTitleW, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    }
    return 0;
}
/* Asks (true: the user answered - g_crashResult says what came of it; false: no message could be shown). */
static bool fire_crashAsk(void) {
    DWORD tid = 0;
    HANDLE th;
    volatile int seen = 0;
    int waited = 0;
    fire_crashMakeMessage();
    if (!MultiByteToWideChar(CP_UTF8, 0, g_crashTitle, -1, g_crashTitleW, (int)(sizeof g_crashTitleW / sizeof g_crashTitleW[0]))) g_crashTitleW[0] = 0;
    if (!MultiByteToWideChar(CP_UTF8, 0, g_crashText, -1, g_crashTextW, (int)(sizeof g_crashTextW / sizeof g_crashTextW[0]))) return false;
    g_crashOwner = 0; g_crashLoaded = 0; g_crashResult = 0;
    th = CreateThread(NULL, 256 * 1024, fire_crashDialog, NULL, 0, &tid);
    if (!th) return false;
    for (;;) {
        if (WaitForSingleObject(th, 100) == WAIT_OBJECT_0) break;
        waited += 100;
        if (!seen && g_crashLoaded && g_crashEnum) g_crashEnum(tid, fire_crashSeen, (LPARAM)&seen);
        if (!seen && waited >= 15000) {   /* (no message after 15 s: a lock the crash holds - written without asking) */
            if (InterlockedCompareExchange(&g_crashOwner, 2, 0) == 0) { CloseHandle(th); return false; }
            WaitForSingleObject(th, 5000);   /* (the user said yes just now: the thread writes it) */
            break;
        }
    }
    CloseHandle(th);
    return g_crashResult != 0;
}
void fire_crashWindowed(const char* name, const char* about) {
    int mode = fire_crashMode();
    g_crashUi = 0;
    if (!mode) return;
    fire_crashSetupDirs();
    if (name && *name) fire_cuCat(g_crashName, 0, sizeof g_crashName, name);
    else fire_crashNameOf(g_crashExe);
    if (about) fire_cuCat(g_crashAbout, 0, sizeof g_crashAbout, about);
    g_crashUi = mode;
}
/* A program for Windows with the subsystem gui (the PE header of the executable says it: a native program, the C VM bundled with a program). */
static inline void fire_crashAuto(void) {
#if !defined(FIRE_VM_LIBRARY)
    const unsigned char* base = (const unsigned char*)GetModuleHandleW(NULL);
    const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
    if (base && dos->e_magic == IMAGE_DOS_SIGNATURE) {
        const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
        if (nt->Signature == IMAGE_NT_SIGNATURE && nt->OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI)
#ifdef FIRE_VM
            fire_crashWindowed(NULL, "the C VM, Windows");
#else
            fire_crashWindowed(NULL, "native, Windows");
#endif
    }
#endif
}
void fire_crashOffer(const char* first, const char* rest) {
    int mode = g_crashUi;
    size_t n = 0;
    const char* c;
    bool asked = false;
    if (!mode) return;
    g_crashUi = 0;   /* (once; nothing more is kept) */
    if (!first) first = "";
    for (c = first; *c && *c != '\n' && n + 1 < sizeof g_crashFirst; c++) g_crashFirst[n++] = *c;
    g_crashFirst[n] = 0;
    g_crashFirstArg = first;
    g_crashRestArg = rest;
    fire_crashLocalTime();
    fire_crashMakeHead();
    if (mode == 1) asked = fire_crashAsk();
    if (!asked) g_crashResult = fire_crashSave() ? 1 : 3;
    if (g_crashResult == 1) { fire_cuErr("The crash report was saved to "); fire_cuErr(g_crashPath); fire_cuErr("\n"); }
    else if (g_crashResult == 3) fire_cuErr("The crash report could not be saved (no folder could be written).\n");
}
#else
/* ---- Linux, the BSDs, macOS ---- */
static char g_crashDirs[FIRE_CRASH_DIRS][1024];
static int g_crashDirCount = 0;
static char g_crashTool[1024];       /* zenity, kdialog, osascript ("": none) */
static const char* g_crashToolKind = "";
static bool g_crashDisplay = false;  /* a display to show a dialog on */
static long g_crashTzOff = 0;        /* the local time minus UTC, in seconds (when the program started) */
static void fire_crashAddDir(const char* a, const char* b) {
    size_t n;
    if (!a || !*a || g_crashDirCount >= FIRE_CRASH_DIRS) return;
    if (strlen(a) + (b ? strlen(b) : 0) + 2 >= sizeof g_crashDirs[0]) return;
    n = fire_cuCat(g_crashDirs[g_crashDirCount], 0, sizeof g_crashDirs[0], a);
    while (n > 1 && g_crashDirs[g_crashDirCount][n - 1] == '/') g_crashDirs[g_crashDirCount][--n] = 0;
    if (b) { n = fire_cuCat(g_crashDirs[g_crashDirCount], n, sizeof g_crashDirs[0], "/"); fire_cuCat(g_crashDirs[g_crashDirCount], n, sizeof g_crashDirs[0], b); }
    g_crashDirCount++;
}
/* (days since 1970-01-01 of a date, and back - H. Hinnant's algorithms) */
static long fire_cuDays(long y, long m, long d) {
    long era, yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
static void fire_cuCivil(long long t, int* out) {
    long long days = t / 86400, secs = t % 86400, era, doe, yoe, y, doy, mp, d, m;
    if (secs < 0) { secs += 86400; days--; }
    days += 719468;
    era = (days >= 0 ? days : days - 146096) / 146097;
    doe = days - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    out[0] = (int)(y + (m <= 2)); out[1] = (int)m; out[2] = (int)d;
    out[3] = (int)(secs / 3600); out[4] = (int)(secs / 60 % 60); out[5] = (int)(secs % 60);
}
/* (the local time from time() and the offset found at the start: localtime_r takes a lock and reads files - not in a signal handler) */
static void fire_crashLocalTime(void) { fire_cuCivil((long long)time(NULL) + g_crashTzOff, g_crashTime); }
static void fire_crashSetupTime(void) {
    time_t now = time(NULL);
    struct tm l, g;
    if (!localtime_r(&now, &l) || !gmtime_r(&now, &g)) { g_crashTzOff = 0; return; }
    g_crashTzOff = (fire_cuDays(l.tm_year + 1900L, l.tm_mon + 1L, l.tm_mday) - fire_cuDays(g.tm_year + 1900L, g.tm_mon + 1L, g.tm_mday)) * 86400L
        + (l.tm_hour - g.tm_hour) * 3600L + (l.tm_min - g.tm_min) * 60L + (l.tm_sec - g.tm_sec);
}
/* (a program of the PATH: its full path into g_crashTool) */
static bool fire_crashFindTool(const char* name) {
    const char* path = getenv("PATH");
    while (path && *path) {
        const char* end = strchr(path, ':');
        size_t n = end ? (size_t)(end - path) : strlen(path);
        if (n > 0 && n + strlen(name) + 2 < sizeof g_crashTool) {
            memcpy(g_crashTool, path, n);
            g_crashTool[n] = '/';
            strcpy(g_crashTool + n + 1, name);
            if (access(g_crashTool, X_OK) == 0) return true;
        }
        if (!end) break;
        path = end + 1;
    }
    g_crashTool[0] = 0;
    return false;
}
static void fire_crashSetupTool(void) {
    g_crashToolKind = "";
#if defined(__APPLE__)
    g_crashDisplay = true;
    if (access("/usr/bin/osascript", X_OK) == 0) { strcpy(g_crashTool, "/usr/bin/osascript"); g_crashToolKind = "osascript"; }
#else
    {
        const char* x = getenv("DISPLAY");
        const char* w = getenv("WAYLAND_DISPLAY");
        const char* desk = getenv("XDG_CURRENT_DESKTOP");
        bool kde = desk && strstr(desk, "KDE") != NULL;
        g_crashDisplay = (x && *x) || (w && *w);
        if (kde && fire_crashFindTool("kdialog")) g_crashToolKind = "kdialog";
        else if (fire_crashFindTool("zenity")) g_crashToolKind = "zenity";
        else if (fire_crashFindTool("kdialog")) g_crashToolKind = "kdialog";
    }
#endif
}
static void fire_crashSetupDirs(void) {
    const char* dir = getenv("FIRE_CRASH_DIR");
    const char* home = getenv("HOME");
    const char* tmp = getenv("TMPDIR");
    g_crashDirCount = 0;
    fire_crashAddDir(dir, NULL);
    if (g_crashExe[0]) {
        char own[1024];
        char* slash;
        fire_cuCat(own, 0, sizeof own, g_crashExe);
        slash = strrchr(own, '/');
        /* (not into the bundle of an application of macOS: it is signed) */
        if (slash && slash != own && !strstr(own, ".app/Contents/")) { *slash = 0; fire_crashAddDir(own, NULL); }
    }
    if (home && *home) { fire_crashAddDir(home, "Documents"); fire_crashAddDir(home, "Desktop"); fire_crashAddDir(home, NULL); }
    fire_crashAddDir(tmp && *tmp ? tmp : "/tmp", NULL);
}
static void fire_crashWriteAll(int fd, const char* s, size_t n) {
    while (n > 0) {
        ssize_t w = write(fd, s, n);
        if (w <= 0) return;
        s += w;
        n -= (size_t)w;
    }
}
/* The file: in the first folder where it can be created (true: written, g_crashPath says where). */
static bool fire_crashSave(const char* first, const char* rest) {
    int d, k;
    for (d = 0; d < g_crashDirCount; d++)
        for (k = 1; k < 100; k++) {
            size_t at = fire_cuCat(g_crashPath, 0, sizeof g_crashPath, g_crashDirs[d]);
            int fd;
            if (at == 0 || g_crashPath[at - 1] != '/') at = fire_cuCat(g_crashPath, at, sizeof g_crashPath, "/");
            fire_crashStem(g_crashPath, at, sizeof g_crashPath, k);
            fd = open(g_crashPath, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
            if (fd < 0) {
                if (errno == EEXIST) continue;
                break;
            }
            fire_crashWriteAll(fd, g_crashHead, strlen(g_crashHead));
            fire_crashWriteAll(fd, first, strlen(first));
            if (!*first || first[strlen(first) - 1] != '\n') fire_crashWriteAll(fd, "\n", 1);
            if (rest) fire_crashWriteAll(fd, rest, strlen(rest));
            close(fd);
            return true;
        }
    g_crashPath[0] = 0;
    return false;
}
/* The dialog: /bin/sh runs it in a process of its own and the program does not wait for it (it ends now). Its arguments: the tool, its kind, the title, the
 * text, the file. "Don't save" removes the file; an error of the tool (an option it does not know, no display after all) keeps it. */
static const char kFireCrashScript[] =
    "exec </dev/null >/dev/null 2>&1\n"
    "t=$1 k=$2 title=$3 msg=$4 f=$5\n"
    "case $k in\n"
    "zenity) \"$t\" --question --no-markup --title=\"$title\" --text=\"$msg\" --ok-label=Save --cancel-label=\"Don't save\"; r=$?\n"
    "  if [ $r -eq 0 ]; then \"$t\" --info --no-markup --title=\"$title\" --text=\"The crash report was saved to $f\"; elif [ $r -eq 1 ]; then rm -f \"$f\"; fi;;\n"
    "kdialog) \"$t\" --title \"$title\" --warningyesno \"$msg\" --yes-label Save --no-label \"Don't save\"; r=$?\n"
    "  if [ $r -eq 0 ]; then \"$t\" --title \"$title\" --msgbox \"The crash report was saved to $f\"; elif [ $r -eq 1 ]; then rm -f \"$f\"; fi;;\n"
    "osascript) r=$(\"$t\" -e 'on run argv' -e 'display alert (item 1 of argv) message (item 2 of argv) as critical buttons {\"Close\", \"Save\"} default button \"Save\"' -e 'end run' \"$title\" \"$msg\")\n"
    "  case $r in *:Save*) \"$t\" -e 'on run argv' -e 'display alert (item 1 of argv) message (item 2 of argv)' -e 'end run' \"$title\" \"The crash report was saved to $f\";; *:Close*) rm -f \"$f\";; esac;;\n"
    "esac\n";
static bool fire_crashAsk(void) {
    char* argv[10];
    pid_t pid;
#if defined(__APPLE__)
    char** env = *_NSGetEnviron();
#else
    extern char** environ;
    char** env = environ;
#endif
    if (!g_crashToolKind[0] || !g_crashDisplay || isatty(2)) return false;
    fire_crashMakeMessage();
    argv[0] = (char*)"/bin/sh"; argv[1] = (char*)"-c"; argv[2] = (char*)kFireCrashScript; argv[3] = (char*)"sh";
    argv[4] = g_crashTool; argv[5] = (char*)g_crashToolKind; argv[6] = g_crashTitle; argv[7] = g_crashText; argv[8] = g_crashPath; argv[9] = NULL;
    return posix_spawn(&pid, "/bin/sh", NULL, NULL, argv, env) == 0;
}
void fire_crashWindowed(const char* name, const char* about) {
    int mode = fire_crashMode();
    g_crashUi = 0;
    if (!mode) return;
    if (fire_plat_programPath(g_crashExe, sizeof g_crashExe) <= 0) g_crashExe[0] = 0;
    if (name && *name) fire_cuCat(g_crashName, 0, sizeof g_crashName, name);
    else fire_crashNameOf(g_crashExe);
    if (about) fire_cuCat(g_crashAbout, 0, sizeof g_crashAbout, about);
    fire_crashSetupDirs();
    fire_crashSetupTool();
    fire_crashSetupTime();
    g_crashUi = mode;
}
static inline void fire_crashAuto(void) { }
void fire_crashOffer(const char* first, const char* rest) {
    int mode = g_crashUi;
    size_t n = 0;
    const char* c;
    if (!mode) return;
    g_crashUi = 0;   /* (once; nothing more is kept) */
    if (!first) first = "";
    for (c = first; *c && *c != '\n' && n + 1 < sizeof g_crashFirst; c++) g_crashFirst[n++] = *c;
    g_crashFirst[n] = 0;
    fire_crashLocalTime();
    fire_crashMakeHead();
    if (!fire_crashSave(first, rest)) { fire_cuErr("The crash report could not be saved (no folder could be written).\n"); return; }
    if (mode == 1 && fire_crashAsk()) { fire_cuErr("A dialog asks whether to keep the crash report "); fire_cuErr(g_crashPath); fire_cuErr("\n"); }
    else { fire_cuErr("The crash report was saved to "); fire_cuErr(g_crashPath); fire_cuErr("\n"); }
}
#endif
/* (the report a crash of the guards kept: offered when the process ends) */
static inline void fire_crashOfferKept(void) { if (g_crashUi && g_crashKeptLen > 0) fire_crashOffer(g_crashKept, NULL); }
#else
/* (no message on this system: what was written to stderr is all) */
void fire_crashWindowed(const char* name, const char* about) { (void)name; (void)about; }
void fire_crashOffer(const char* first, const char* rest) { (void)first; (void)rest; }
static inline void fire_crashKeep(const char* text, size_t n) { (void)text; (void)n; }
static inline void fire_crashAuto(void) { }
static inline void fire_crashOfferKept(void) { }
#endif
#endif

/* ---------------------------------------------------------------------------------------------------------------------
 * The guards (see "The guards" near the top): the stack limit, the memory reserve, the crash handler. In the one translation unit with the runtime's state.
 * --------------------------------------------------------------------------------------------------------------------- */
#if defined(FIRE_RT_IMPLEMENTATION) && !defined(FIRE_LIBRARY) && !defined(__cplusplus)
#ifdef FIRE_VM
/* The VM in C: the frames of its program as the trace of a crash (vm_trace.c), the end of a stack overflow it counted in frames (vm_core.c). */
void fire_vmCrashTrace(void (*put)(const char* text));
void fire_vmGuardCaught(void);
#endif
/* SIGPIPE is ignored (DECISIONS 14.12.2026 (6)): a write to a pipe or a socket whose reader is gone is the write's error (EPIPE), not the end of the program -
 * print to a stdout nobody reads any more drops the text, a stream, a socket, a process's input report it as their other write errors. Set at the start of
 * every fire program (fire_guardInit: the VM, a native program; not a library - its host decides); a child the program starts gets the default back before
 * its exec (packages/process, `fire exec`). Windows has no such signal. */
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && (defined(__unix__) || defined(__APPLE__))
#include <signal.h>
#endif
static inline void fire_pipeSignalIgnore(void) {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && (defined(__unix__) || defined(__APPLE__)) && defined(SIGPIPE)
    signal(SIGPIPE, SIG_IGN);
#endif
}
#ifdef FIRE_GUARDS
#if defined(_WIN32)
#include <windows.h>
#else
#include <signal.h>
#include <unistd.h>
#include <sys/resource.h>
#if !defined(__APPLE__)
/* (the file asks for POSIX 2008 only: sigaltstack and its flag are XSI) */
int sigaltstack(const stack_t* ss, stack_t* old);
#ifndef SS_DISABLE
#if defined(__linux__)
#define SS_DISABLE 2
#else
#define SS_DISABLE 4
#endif
#endif
#endif
#if defined(__GLIBC__) || defined(__APPLE__)
#include <execinfo.h>
#define FIRE_GUARD_BACKTRACE 1
#endif
#if !defined(__APPLE__) && !defined(__TINYC__)
#include <pthread.h>
#if defined(__FreeBSD__) || defined(__OpenBSD__)
#include <pthread_np.h>
#endif
#elif defined(__APPLE__)
#include <pthread.h>
#endif
#endif
/* The reserve: one block held from the start, given back when an allocation fails (g_oomLock: who changes it). */
static void* g_oomReserve = NULL;
static fire_atomic32 g_oomLock;
static void fire_oomLockTake(void) { while (fire_atomic_exchange(&g_oomLock, 1) != 0) { } }
static void fire_oomLockGive(void) { fire_atomic_store(&g_oomLock, 0); }
/* Gives the reserve back (true: there was one). */
static bool fire_reserveDrop(void) {
    void* r;
    fire_oomLockTake();
    r = g_oomReserve;
    g_oomReserve = NULL;
    fire_oomLockGive();
    if (!r) return false;
    free(r);
    return true;
}
/* Takes the reserve again (true: it is held). */
static bool fire_reserveTake(void) {
    void* r;
    bool held;
    fire_oomLockTake();
    held = g_oomReserve != NULL;
    fire_oomLockGive();
    if (held) return true;
    r = malloc(FIRE_OOM_RESERVE);
    if (!r) return false;
    memset(r, 0xA5, FIRE_OOM_RESERVE);   /* (touched: the pages are the program's, not only promised) */
    fire_oomLockTake();
    if (!g_oomReserve) { g_oomReserve = r; r = NULL; }
    fire_oomLockGive();
    free(r);
    return true;
}
/* An allocation that worked only with the reserve: the OutOfMemoryException is pending on this strand - its next function entry or safe point throws it
 * (a strand of a package that is not attached to the runtime has none: the reserve is gone without an exception). */
static void fire_oomAfter(bool got) {
    if (!got) { fire_reserveTake(); return; }   /* (too large even with the reserve: the caller fails as it did before - the reserve is taken again) */
#if defined(FIRE_TASK_STATE)
    if (!fire_curTask) return;
#endif
    g_guard |= FIRE_GUARD_OOM;
    g_stackLimit = UINTPTR_MAX;   /* (every entry of a fire function trips) */
    g_tick = 0;                   /* (the next safe point of a loop or a function with threads looks at the guards) */
}
void* fire_mallocSlow(size_t n) {
    void* p;
    if (n == 0 || !fire_reserveDrop()) return NULL;
    p = malloc(n);
    fire_oomAfter(p != NULL);
    return p;
}
void* fire_callocSlow(size_t count, size_t size) {
    void* p;
    if (count == 0 || size == 0 || !fire_reserveDrop()) return NULL;
    p = calloc(count, size);
    fire_oomAfter(p != NULL);
    return p;
}
void* fire_reallocSlow(void* q, size_t n) {
    void* p;
    if (n == 0 || !fire_reserveDrop()) return NULL;
    p = realloc(q, n);
    fire_oomAfter(p != NULL);
    return p;
}

/* ---- The crash report: written without the allocator and without stdio (the state of either may be what crashed) ---- */
static void fire_crashPut(const char* text) {
    size_t n = strlen(text);
    fire_crashKeep(text, n);   /* (a program with a window: the text for its message and its file, section 15) */
#if defined(_WIN32)
    DWORD written;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), text, (DWORD)n, &written, NULL);
#else
    while (n > 0) {
        ssize_t w = write(2, text, n);
        if (w <= 0) break;
        text += w;
        n -= (size_t)w;
    }
#endif
}
static void fire_crashNum(char* out, uint64_t v, unsigned base, int minDigits) {
    char tmp[24];
    int n = 0, i;
    do { unsigned d = (unsigned)(v % base); tmp[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v != 0 || n < minDigits);
    for (i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = 0;
}
#ifndef FIRE_VM
/* One frame of the trace: `   at Store.Find (main.fire:2)`, as fire_traceFormat writes it. */
static void fire_crashFrame(const FireFnInfo* fn, int32_t line) {
    char num[24];
    const char* file = fn ? fn->file : NULL;
    fire_crashPut("   at ");
    fire_crashPut(fn && fn->name ? fn->name : "?");
    fire_crashPut(" (");
    if (!file) fire_crashPut("prelude");
    else if (FIRE_TRACE_IS_NATIVE(file)) fire_crashPut(file + 1);
    else {
        fire_crashPut(file);
        if (line < 0) line = -line;
        if (g_stackTrace == FIRE_TRACE_LINES && line > 0) { fire_crashNum(num, (uint64_t)line, 10, 1); fire_crashPut(":"); fire_crashPut(num); }
    }
    fire_crashPut(")\n");
}
#endif
static volatile int g_crashFrames = 0;   /* (the frames written: none - the raw addresses follow) */
#ifndef FIRE_VM
/* The native build: the chain of the frames of this strand (g_traceTop) - at most the 48 innermost and the 16 outermost, like a trace. */
static void fire_crashFireFrames(void) {
    const FireTFrame* f;
    uint32_t total = 0, i = 0;
    char num[24];
    for (f = g_traceTop; f && total < 100000000u; f = f->prev) if (f->fn) total++;
    for (f = g_traceTop; f; f = f->prev) {
        if (!f->fn) continue;
        if (total <= FIRE_TRACE_MAX || i < FIRE_TRACE_INNER || i >= total - FIRE_TRACE_OUTER) { fire_crashFrame(f->fn, f->line); g_crashFrames++; }
        else if (i == FIRE_TRACE_INNER) {
            fire_crashNum(num, (uint64_t)(total - FIRE_TRACE_MAX), 10, 1);
            fire_crashPut("   ... "); fire_crashPut(num); fire_crashPut(" more frames ...\n");
        }
        i++;
    }
}
#else
static void fire_crashVmFrame(const char* text) { fire_crashPut(text); g_crashFrames++; }
#endif
/* The raw return addresses of the C stack, where the fire frames cannot be had (`#stacktrace off`, a crash outside fire code). */
static void fire_crashRaw(void) {
#if defined(FIRE_GUARD_BACKTRACE)
    void* frames[64];
    int n = backtrace(frames, 64);
    fire_crashPut("   (no fire stack trace; the native frames:)\n");
    backtrace_symbols_fd(frames, n, 2);
    {   /* (they go to stderr only: the report of a program with a window keeps their addresses) */
        char num[24];
        int i;
        for (i = 0; i < n; i++) {
            fire_crashKeep("   at 0x", 8);
            fire_crashNum(num, (uint64_t)(uintptr_t)frames[i], 16, 1);
            fire_crashKeep(num, strlen(num));
            fire_crashKeep("\n", 1);
        }
    }
#elif defined(_WIN32)
    void* frames[64];
    USHORT n = CaptureStackBackTrace(0, 64, frames, NULL), i;
    char num[24];
    fire_crashPut("   (no fire stack trace; the native frames:)\n");
    for (i = 0; i < n; i++) {
        HMODULE mod = NULL;
        char name[MAX_PATH];
        fire_crashPut("   at 0x");
        fire_crashNum(num, (uint64_t)(uintptr_t)frames[i], 16, 1);
        fire_crashPut(num);
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)frames[i], &mod) && mod
            && GetModuleFileNameA(mod, name, sizeof name)) {
            const char* base = name;
            const char* c;
            for (c = name; *c; c++) if (*c == '\\' || *c == '/') base = c + 1;
            fire_crashPut(" ("); fire_crashPut(base); fire_crashPut("+0x");
            fire_crashNum(num, (uint64_t)((uintptr_t)frames[i] - (uintptr_t)mod), 16, 1);
            fire_crashPut(num); fire_crashPut(")");
        }
        fire_crashPut("\n");
    }
#else
    fire_crashPut("   (no fire stack trace)\n");
#endif
}
/* The trace of the crash: the fire frames as far as they can be read, else the raw addresses. A fault while they are read (a frame that is not there any
 * more) ends the report there (the handler is entered again: fire_crashEnter). */
static volatile int g_crashStage = 0;
static void fire_crashTrace(void) {
    g_crashStage = 2;
    if (g_stackTrace != FIRE_TRACE_OFF) {
#ifdef FIRE_VM
        fire_vmCrashTrace(fire_crashVmFrame);
#else
        fire_crashFireFrames();
#endif
    }
    g_crashStage = 3;
    if (!g_crashFrames) fire_crashRaw();
}
/* The output of the program so far goes first, if stdout can be had without waiting (the crash may have happened inside stdio). */
static void fire_crashFlush(void) {
#if defined(_WIN32)
    fflush(stdout);
#else
    if (ftrylockfile(stdout) == 0) { fflush(stdout); funlockfile(stdout); }
#endif
}
/* (tell: not from a signal or an exception of Windows - only then does the debugger hear of the end; its lock and allocator may be what crashed, and the
 * debugger sees the end anyway when the connection closes, with the exit code of the process) */
FIRE_NORETURN static void fire_crashEnd(bool tell) {
#ifdef FIRE_DEBUG
    if (tell && g_dbgArmed) fire_dbgExited(FIRE_CRASH_EXIT);
#else
    (void)tell;
#endif
    /* (a program with a window: the message and the file of section 15 - once; a fault in there ends the process at once, fire_crashEnter) */
    if (g_crashStage != 4) { g_crashStage = 4; fire_crashOfferKept(); }
#if defined(_WIN32)
    TerminateProcess(GetCurrentProcess(), FIRE_CRASH_EXIT);
#endif
    _exit(FIRE_CRASH_EXIT);
}
void fire_crash(const char* what) {
    g_crashStage = 1;
    fire_crashFlush();
    fire_crashPut("Fatal error: ");
    fire_crashPut(what);
    fire_crashPut("\n");
    fire_crashTrace();
    fire_crashEnd(true);
}
/* (a second fault inside the report: what was written stays, the process ends) */
static bool fire_crashEnter(void) {
    if (g_crashStage == 0) { g_crashStage = 1; return true; }
    if (g_crashStage == 4) { fire_crashEnd(false); return false; }   /* (a fault while the message or the file of a program with a window is made) */
    if (g_crashStage == 2 && !g_crashFrames) { g_crashStage = 3; fire_crashPut("   (the fire stack trace could not be read)\n"); fire_crashRaw(); }
    else fire_crashPut("   (the rest of the stack trace could not be read)\n");
    fire_crashEnd(false);
    return false;
}
/* The report of a stack overflow the entry checks did not see - the stack guard is off (`--stack-guard off`, Performance), or the overflow lies in C - without
 * an address (it would differ from run to run): "Fatal error: Stack overflow: the calls are nested too deeply (SIGSEGV on the stack)". */
#define FIRE_CRASH_STACK "Stack overflow: the calls are nested too deeply"
/* Does the fault lie in the last part of the stack of this strand (below the soft limit, within a megabyte): a stack overflow the entry checks did not see
 * (deep recursion in the runtime or in C, a frame larger than the reserve). */
static bool fire_crashOnStack(uintptr_t at) {
    uintptr_t soft = g_stackSoft;
    return soft != 0 && soft != UINTPTR_MAX && at < soft && at + 1024u * 1024u > soft;
}
#if defined(_WIN32)
static LONG WINAPI fire_crashVeh(EXCEPTION_POINTERS* e) {
    const char* what;
    char num[24];
    DWORD code = e->ExceptionRecord->ExceptionCode;
    uintptr_t at = 0;
    bool onStack = false;
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
            at = e->ExceptionRecord->NumberParameters >= 2 ? (uintptr_t)e->ExceptionRecord->ExceptionInformation[1] : 0;
            onStack = fire_crashOnStack(at);
            what = onStack ? FIRE_CRASH_STACK " (EXCEPTION_ACCESS_VIOLATION on the stack)" : "Access violation (EXCEPTION_ACCESS_VIOLATION)";
            break;
        case EXCEPTION_STACK_OVERFLOW: what = FIRE_CRASH_STACK " (EXCEPTION_STACK_OVERFLOW)"; break;
        case EXCEPTION_IN_PAGE_ERROR: what = "Bus error (EXCEPTION_IN_PAGE_ERROR)"; break;
        case EXCEPTION_DATATYPE_MISALIGNMENT: what = "Bus error (EXCEPTION_DATATYPE_MISALIGNMENT)"; break;
        case EXCEPTION_ILLEGAL_INSTRUCTION: what = "Illegal instruction (EXCEPTION_ILLEGAL_INSTRUCTION)"; break;
        case EXCEPTION_PRIV_INSTRUCTION: what = "Illegal instruction (EXCEPTION_PRIV_INSTRUCTION)"; break;
        case EXCEPTION_INT_DIVIDE_BY_ZERO: what = "Arithmetic error (EXCEPTION_INT_DIVIDE_BY_ZERO)"; break;
        case EXCEPTION_INT_OVERFLOW: what = "Arithmetic error (EXCEPTION_INT_OVERFLOW)"; break;
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: what = "Access violation (EXCEPTION_ARRAY_BOUNDS_EXCEEDED)"; break;
        default: return EXCEPTION_CONTINUE_SEARCH;   /* (anything else - a C++ exception, a breakpoint - is not a crash of ours) */
    }
    if (!fire_crashEnter()) return EXCEPTION_CONTINUE_SEARCH;
    fire_crashFlush();
    fire_crashPut("Fatal error: ");
    fire_crashPut(what);
    if (code == EXCEPTION_ACCESS_VIOLATION && !onStack) { fire_crashNum(num, (uint64_t)at, 16, 1); fire_crashPut(" at address 0x"); fire_crashPut(num); }
    fire_crashPut("\n");
    fire_crashTrace();
    fire_crashEnd(false);
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
#ifndef SA_ONSTACK
#define SA_ONSTACK 0x08000000
#endif
#ifndef SA_NODEFER
#define SA_NODEFER 0x40000000
#endif
static void fire_crashSignal(int sig, siginfo_t* info, void* context) {
    const char* what;
    char num[24];
    uintptr_t at = info ? (uintptr_t)info->si_addr : 0;
    bool onStack = (sig == SIGSEGV || sig == SIGBUS) && fire_crashOnStack(at);
    (void)context;
    if (!fire_crashEnter()) return;
    switch (sig) {
        case SIGSEGV: what = onStack ? FIRE_CRASH_STACK " (SIGSEGV on the stack)" : "Segmentation fault (SIGSEGV)"; break;
        case SIGBUS: what = onStack ? FIRE_CRASH_STACK " (SIGBUS on the stack)" : "Bus error (SIGBUS)"; break;
        case SIGFPE: what = "Arithmetic error (SIGFPE)"; break;
        case SIGILL: what = "Illegal instruction (SIGILL)"; break;
        default: what = "Signal"; break;
    }
    fire_crashFlush();
    fire_crashPut("Fatal error: ");
    fire_crashPut(what);
    if ((sig == SIGSEGV || sig == SIGBUS) && !onStack) { fire_crashNum(num, (uint64_t)at, 16, 1); fire_crashPut(" at address 0x"); fire_crashPut(num); }
    fire_crashPut("\n");
    fire_crashTrace();
    fire_crashEnd(false);
}
#endif
/* The stack of a system thread: its lowest usable address and size (false: not known). */
static bool fire_stackOfThread(uintptr_t* low, size_t* size, bool mainThread) {
    uintptr_t here = FIRE_SP();
#if defined(_WIN32)
    MEMORY_BASIC_INFORMATION mbi;
    (void)mainThread;
    if (!VirtualQuery((LPCVOID)here, &mbi, sizeof mbi) || !mbi.AllocationBase) return false;
    *low = (uintptr_t)mbi.AllocationBase + 3u * 4096u;   /* (the guard pages at the end of the reservation) */
    *size = here > *low ? here - *low : 0;
    return true;
#else
    if (mainThread) {
        /* (the main thread: the limit of its stack below the place where the program started - what lies above, the arguments and the environment, is small) */
        struct rlimit rl;
        size_t limit = 8u * 1024u * 1024u;
        if (getrlimit(RLIMIT_STACK, &rl) == 0 && rl.rlim_cur != RLIM_INFINITY && rl.rlim_cur < (rlim_t)1024u * 1024u * 1024u) limit = (size_t)rl.rlim_cur;
        if (limit < 256u * 1024u) return false;
        limit -= 128u * 1024u;
        *low = here - limit;
        *size = limit;
        return true;
    }
#if defined(__APPLE__)
    {
        pthread_t self = pthread_self();
        uintptr_t top = (uintptr_t)pthread_get_stackaddr_np(self);
        size_t n = pthread_get_stacksize_np(self);
        if (!top || n == 0) return false;
        *low = top - n + 4096u;
        *size = n;
        return true;
    }
#elif defined(__TINYC__)
    return false;
#else
    {
        pthread_attr_t attr;
        void* addr = NULL;
        size_t n = 0;
#if defined(__FreeBSD__) || defined(__OpenBSD__)
        pthread_attr_init(&attr);
        if (pthread_attr_get_np(pthread_self(), &attr) != 0) { pthread_attr_destroy(&attr); return false; }
#else
        extern int pthread_getattr_np(pthread_t, pthread_attr_t*);
        if (pthread_getattr_np(pthread_self(), &attr) != 0) return false;
#endif
        if (pthread_attr_getstack(&attr, &addr, &n) != 0 || !addr || n == 0) { pthread_attr_destroy(&attr); return false; }
        pthread_attr_destroy(&attr);
        *low = (uintptr_t)addr + 4096u;
        *size = n;
        return true;
    }
#endif
#endif
}
static void fire_stackGuardBounds(uintptr_t low, size_t size) {
    size_t soft = size / 8, hard;
    if (size < 128u * 1024u) { g_stackSoft = g_stackHard = 0; if (!(g_guard & FIRE_GUARD_OOM)) g_stackLimit = 0; return; }
    if (soft < 32u * 1024u) soft = 32u * 1024u;
    if (soft > 256u * 1024u) soft = 256u * 1024u;
    hard = soft / 4;
    if (hard < 16u * 1024u) hard = 16u * 1024u;
    g_stackSoft = low + soft;
    g_stackHard = low + hard;
    if (!(g_guard & FIRE_GUARD_OOM)) g_stackLimit = (g_guard & FIRE_GUARD_SO) ? g_stackHard : g_stackSoft;
}
static bool g_guardsOn = false;
/* A system thread that runs fire code gets a stack of its own for the crash handler too (the stack of a signal is per thread). */
static void fire_guardThreadAltStack(void) {
#if !defined(_WIN32)
    if (g_guardsOn) {
        stack_t ss, old;
        if (sigaltstack(NULL, &old) == 0 && (old.ss_flags & SS_DISABLE)) {
            void* p = malloc(64 * 1024);
            if (!p) return;
            memset(&ss, 0, sizeof ss);
            ss.ss_sp = p;
            ss.ss_size = 64 * 1024;
            if (sigaltstack(&ss, NULL) != 0) free(p);   /* (kept for the life of the thread) */
        }
    }
#endif
}
/* The thread ends: the stack of its crash handler (fire_guardThreadAltStack: 64 KB it malloc'ed itself) goes, or every thread that ended would keep it. */
void fire_stackGuardEnd(void) {
#if !defined(_WIN32)
    if (g_guardsOn) {
        stack_t old, off;
        if (sigaltstack(NULL, &old) == 0 && !(old.ss_flags & SS_DISABLE) && old.ss_size == 64 * 1024 && old.ss_sp) {
            memset(&off, 0, sizeof off);
            off.ss_flags = SS_DISABLE;
            off.ss_size = 64 * 1024;   /* (some systems insist on a size) */
            if (sigaltstack(&off, NULL) == 0) free(old.ss_sp);
        }
    }
#endif
}
void fire_stackGuardSet(const void* low, size_t size) {
    uintptr_t l;
    size_t n;
#if defined(FIRE_TASK_STATE)
    if (!fire_curTask) return;
#endif
    fire_guardThreadAltStack();
    if (low) { fire_stackGuardBounds((uintptr_t)low, size); return; }
    if (fire_stackOfThread(&l, &n, false)) fire_stackGuardBounds(l, n);
#if defined(_WIN32)
    { ULONG guarantee = 64u * 1024u; SetThreadStackGuarantee(&guarantee); }   /* (room for the handler of a stack overflow) */
#endif
}
/* The crash handler: on a stack of its own (sigaltstack), so that it runs after a stack overflow too. */
void fire_guardInit(void) {
    uintptr_t low;
    size_t size;
    fire_pipeSignalIgnore();
    if (g_guardsOn) return;
#if defined(FIRE_TASK_STATE)
    fire_strandAttach();   /* (the main program's strand holds the bounds: it gets its state here, before fire_threadsInit) */
#endif
    if (fire_stackOfThread(&low, &size, true)) fire_stackGuardBounds(low, size);
    fire_reserveTake();
    fire_crashAuto();   /* (Windows: an executable of the subsystem gui has the message of section 15) */
    {
        const char* off = getenv("FIRE_NO_CRASH_HANDLER");   /* (a debugger or a sanitizer that wants the signals itself) */
        if (off && *off && *off != '0') return;
    }
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    return;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
    return;
#endif
#endif
    g_guardsOn = true;
#if defined(_WIN32)
    { ULONG guarantee = 64u * 1024u; SetThreadStackGuarantee(&guarantee); }
    AddVectoredExceptionHandler(0, fire_crashVeh);
#else
    {
        static char altStack[64 * 1024];
        stack_t ss;
        struct sigaction sa;
        int i;
        static const int sigs[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL };
#if defined(FIRE_GUARD_BACKTRACE)
        { void* warm[2]; backtrace(warm, 2); }   /* (the first call loads what it needs - not in the handler) */
#endif
        memset(&ss, 0, sizeof ss);
        ss.ss_sp = altStack;
        ss.ss_size = sizeof altStack;
        ss.ss_flags = 0;
        sigaltstack(&ss, NULL);
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = fire_crashSignal;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
        sigemptyset(&sa.sa_mask);
        for (i = 0; i < 4; i++) sigaction(sigs[i], &sa, NULL);
    }
#endif
}
Value fire_oomThrow(void) { return fireError("OutOfMemoryException", "Out of memory."); }
Value fire_guardTrip(void) {
    if (g_guard & FIRE_GUARD_OOM) {
        g_guard = (uint8_t)((g_guard & ~FIRE_GUARD_OOM) | FIRE_GUARD_RESERVE);
        g_stackLimit = (g_guard & FIRE_GUARD_SO) ? g_stackHard : g_stackSoft;
        return fire_oomThrow();
    }
    if (FIRE_SP() >= g_stackLimit) return Undef();
    if (g_guard & FIRE_GUARD_SO) fire_crash("Stack overflow: the stack ran out while a StackOverflowException was being handled.");
    g_guard |= FIRE_GUARD_SO;
    g_stackLimit = g_stackHard;
    return fireError("StackOverflowException", "Stack overflow: the calls are nested too deeply.");
}
void fire_guardCaught(void) {
    if (g_guard & FIRE_GUARD_SO) {
        g_guard &= (uint8_t)~FIRE_GUARD_SO;
        if (!(g_guard & FIRE_GUARD_OOM)) g_stackLimit = g_stackSoft;
    }
#ifdef FIRE_VM
    if (g_guard & FIRE_GUARD_FRAMES) { g_guard &= (uint8_t)~FIRE_GUARD_FRAMES; fire_vmGuardCaught(); }
#endif
    if ((g_guard & FIRE_GUARD_RESERVE) && fire_reserveTake()) g_guard &= (uint8_t)~FIRE_GUARD_RESERVE;
}
#else
/* (no guards on this platform: the checks are constants, the program ends as before) */
void fire_stackGuardSet(const void* low, size_t size) { (void)low; (void)size; }
void fire_stackGuardEnd(void) {}
void fire_guardInit(void) { fire_pipeSignalIgnore(); fire_crashAuto(); }
Value fire_oomThrow(void) { return fireError("OutOfMemoryException", "Out of memory."); }
Value fire_guardTrip(void) { return Undef(); }
void fire_guardCaught(void) {
#ifdef FIRE_VM
    if (g_guard & FIRE_GUARD_FRAMES) { g_guard &= (uint8_t)~FIRE_GUARD_FRAMES; fire_vmGuardCaught(); }
#endif
}
void fire_crash(const char* what) {
    char first[600];
    char* trace;
    fflush(stdout);
    snprintf(first, sizeof first, "Fatal error: %s", what);
    fprintf(stderr, "%s\n", first);
    trace = fire_traceTextHere();
    if (trace) fputs(trace, stderr);
    fflush(stderr);
    fire_crashOffer(first, trace);
    free(trace);
    fire_plat_exit(FIRE_CRASH_EXIT);
}
#endif
#endif

FIRE_END

/* (without an optimiser, the macros that evaluate their argument twice: the generated code and the bridges give a name, `&name` or `*pointer` here, no call) */
#ifdef FIRE_UNOPT_MACROS
#ifndef FIRE_SLOT_DOM
#ifdef FIRE_UNCHECKED
#define leafAlive(v) (1)
#else
#define leafAlive(v) FIRE_LIKELY(slotGenGet(FIRE_VSLOT(v)) == FIRE_VGEN(v))
#endif
#define leafAliveP(pv) leafAlive(*(pv))
#endif
#define retainP(pv) FIRE_RETAINQ_(*(pv))
#define releaseP(pv) FIRE_RELEASEQ_(*(pv))
#define truthyP(pv) FIRE_TRUTHYP_(pv)
#define adoptP(pv, list) FIRE_ADOPTP_(pv, list)
#define hoistFromP(pv, from, to) FIRE_HOISTFROMP_(pv, from, to)
#define claimToListP(pv, from, to) FIRE_CLAIMTOLISTP_(pv, from, to)
#define leave(list) ((void)((FIRE_UNLIKELY((list)->head != NULL) || FIRE_UNLIKELY(g_pool.top > (list)->mark)) ? (leaveSlow(list), 0) : 0))
#endif

FIRE_CC_RUNTIME_END

#endif  /* FIRE_RT_H */
