/* native/forge: the compiler of fire in C (docs/spec/FORGE_C.md). This header: the context of one translation and what every part needs - texts,
 * lists, exceptions (setjmp/longjmp on the context), the diagnostics.
 *
 * Texts: columns and lengths count UTF-16 units. A source is decoded into UTF-16 units once (FcU16); every other text is "fc8":
 * each UTF-16 unit as its UTF-8 sequence (a surrogate on its own, 3 bytes), the unit 0 as C0 80 - NUL-terminated, lossless, compared with strcmp.
 * Printed, fc8 becomes UTF-8 (fcOut8). No global state: everything hangs on FcCtx. */
#ifndef FORGE_H
#define FORGE_H

#include "../base/fire_base.h"
#include <setjmp.h>
#include <stdarg.h>
#include <math.h>
#include <inttypes.h>
#include <ctype.h>

/* ---- growing buffers (malloc; for building texts) ---- */
typedef struct FcBuf { char* p; size_t len, cap; } FcBuf;
void fcBufPut(FcBuf* b, const char* s, size_t n);
void fcBufStr(FcBuf* b, const char* s);
void fcBufChar(FcBuf* b, char c);
void fcBufFmt(FcBuf* b, const char* fmt, ...);
void fcBufUnit(FcBuf* b, uint16_t unit);   /* one UTF-16 unit as fc8 */
void fcBufFree(FcBuf* b);

typedef struct FcU16 { uint16_t* p; int len, cap; } FcU16;   /* UTF-16 units (malloc) */
void fcU16Put(FcU16* b, const uint16_t* s, int n);
void fcU16Unit(FcU16* b, uint16_t c);
void fcU16Free(FcU16* b);

/* ---- lists (in the arena of the context): NULL is no list, an empty list is a list ---- */
struct FcList { void** items; int count, cap; bool own; };   /* own: the namespaces of a type of the program's own (FcTypeRef.namespaces) */

/* ---- exceptions: throw and catch on the context ---- */
/* FC_ERR_RESOLVE: an error of the resolver (one: message, line, source; all of a program together: `list` of FcError*); FC_ERR_TYPECHECK: the
 * errors of the type check (`list` of FcDiagnostic*); FC_ERR_LINKER: an error of the linker (its message, area Linker) */
typedef enum FcErrKind { FC_ERR_NONE, FC_ERR_LEX, FC_ERR_PRE, FC_ERR_PARSE, FC_ERR_INTERNAL, FC_ERR_RESOLVE, FC_ERR_TYPECHECK, FC_ERR_LINKER, FC_ERR_COMPILE, FC_ERR_NOTSUPPORTED, FC_ERR_MARKUP, FC_ERR_NATIVE, FC_ERR_PROJECT, FC_ERR_PACKAGE } FcErrKind;   /* FC_ERR_NATIVE: NativeNotSupportedException of the generator (gen/) */
typedef struct FcList FcList;
typedef struct FcError { FcErrKind kind; const char* message; int line, column; const char* file; int source; FcList* list; } FcError;
/* an error the parser went on behind: its source, the names whose declarations were left out with it (const char*), the lines of the member around it (0: none) */
typedef struct FcRecovered { FcError error; int source; FcList* names; int memberFrom, memberTo; } FcRecovered;
/* a `.` at the end of a line with its name at the start of the next (parser.c OpenDot): the lines of both */
typedef struct FcOpenDot { int source, line, nameLine; } FcOpenDot;
typedef struct FcTry { jmp_buf jb; struct FcTry* prev; } FcTry;

/* ---- diagnostics ---- */
typedef enum FcSeverity { FC_SEV_ERROR, FC_SEV_WARNING } FcSeverity;
typedef struct FcDiagnostic { int line; const char* message; FcSeverity severity; const char* code; const char* file; int column; bool showColumn /* the text of the log line gives `file(line,column)`: the warnings of a markup file */;
    int origin /* the source (index of the program) it was reported in + 1; 0: not known - forge serve's checkProject sorts them by file */;
    bool muted /* a warning that `#nowarn` of its file or `noWarn` of its project switches off (fcDiagAt): it is not collected */; } FcDiagnostic;
typedef enum FcWarnTarget { FC_WARN_CLASS, FC_WARN_CONSTRUCTOR, FC_WARN_METHOD, FC_WARN_MEMBER } FcWarnTarget;
typedef struct FcDeclaredWarning { const char* cls; FcWarnTarget target; const char* name; int minArity, maxArity; bool isStatic; int id; const char* text; int line; const char* file; } FcDeclaredWarning;
typedef enum FcArea { FC_AREA_LEXER, FC_AREA_PREPROCESSOR, FC_AREA_PARSER, FC_AREA_RESOLVER, FC_AREA_COMPILER, FC_AREA_LINKER, FC_AREA_NATIVE } FcArea;
typedef struct FcCatalogEntry { const char* code; FcArea area; int literalLength; int partCount; const char** parts; } FcCatalogEntry;

typedef struct FcCustomUnit FcCustomUnit;

typedef struct FcCtx FcCtx;
struct FcCtx {
    FbArena arena;
    unsigned lambdaRefs[17];   /* by the number of parameters: which of them (bit i) some lambda or lambda type of the program declares `ref` (parser.c, programread.c) */
    FcTry* tryTop;
    FcError err;
    /* the symbols of `#if` (case-insensitive: kept in lower case) */
    FcList* symbols;
    /* the collector of warnings: active when `collecting` */
    bool collecting;
    FcList* diags;      /* FcDiagnostic* */
    FcList* declared;   /* FcDeclaredWarning* */
    /* the warnings that are switched off (docs/tools/warnings.md): noWarnNow - the codes of the project whose sources are read now (settings.noWarn; NULL: none),
     * which fcPreprocess leaves on each source; heldWarnings - the warnings that come up while a source is preprocessed (the markup it includes, the
     * resources it converts), kept back until every `#nowarn` of its files is known (preprocessor.c) */
    bool oneFile;           /* a file is read on its own (the formatter): what another file of its program may give - the class of a `class extends`, a prefix of a markup - is no error */
    FcList* noWarnNow;      /* const char* */
    struct FcPreprocessor* heldWarnings;
    /* ErrorCatalog, made on first use */
    FcCatalogEntry* catalog;
    int catalogCount;
    /* the units of the program (Unit.UseCustomUnits) */
    FcList* customUnits;   /* FcCustomUnit* in the order of their declarations */
    FbMap customTable;     /* symbol and name -> FcCustomUnit* */
    /* the namespaces the program declares */
    FbMap declaredNamespaces;
    FbMap exceptionNames;  /* the classes and interfaces of exceptions by their full name - empty when no `catch` of the program has a name behind it (parser.c FindExceptionNames) */
    FbMap unitWords;       /* DefineUnits: the symbols and names of the declared units */
    /* by the index of a source, its import namespaces (NULL: none) */
    FcList* sourceImportNamespaces;
    /* the qualifier of each source (what its names in messages begin with), set by the linker before ParseMultiple; NULL: none */
    /* the linker: the set of included files shared by all sources of a program (NULL: one per source), the effects of its directives */
    FcList* sharedIncluded;
    void (*directiveHook)(struct FcCtx* c, void* state, const char* name, FcList* args, int line, FcList* importNamespaces);
    bool wideElems;         /* the `int` of the program is narrower than 64 bits: `int[64]` is an element type and a type argument of its own (AE_W64) - set before fcResolve */
    int programWordWidth;   /* the width of `word` of the target (0: 64; the generator sets it) */
    int arrayWide;          /* `#arraywidth`: 32 or 64 where the length of an array has more bits than the program's `int`, else 0 (fcSetArrayWidth, before the type checker) */
    void* directiveState;
    int directiveLine;      /* the line of the directive the hook gets, in the text after the preprocessor (fcDiagAt; the line of an `#include`d file is mapped) */
    /* the resources of `new Resource("path")` (fcResolveResources): the full paths, a resource's id is its index; NULL: none */
    FcList* resourcePaths;
    FcList* resourceNames;   /* the names as written, parallel to resourcePaths */
    int resourceBase;        /* a plugin: its numbers start here (fcPluginResourceBase), else 0 */
    bool resourcesNamedOnly; /* the table numbers the resources and says which file is missing, nothing is converted or read (the analysis of `forge serve`) */
    /* told of every file and folder that is read or looked for, before it is (`forge serve`: a remembered analysis holds while they are as they were;
     * fcSeen); NULL: nobody asks */
    void (*fileSeen)(struct FcCtx* c, const char* path);
    void* maps;              /* (mapping.c FcMaps) the `map!T x` of the program; NULL: none asked for */
    /* (serve_diag.c) the analysis of a text that does not parse: the errors are noted here (FcRecovered*) and the parser goes on behind them (parser.c ParseRecovering);
     * NULL: the first one ends it */
    FcList* recovered;
    FcList* openDots;        /* FcOpenDot*: noted for the editor; NULL: nobody asks */
    bool splitDots;          /* such a `.` ends its statement: a source with one is read going on behind its errors */
    FcList* resolveErrors;   /* `resolveAll`: the errors of the resolver (FcError*), which then does not end the analysis; NULL: none */
    bool resolveAll;
    FcList* filesSeen;       /* (the list of `fileSeen`) */
    const void* modelRoot;   /* (model/modelconverter.c) the JSON of the model being converted: where a wrong value stands */
    void* modelResources;    /* (model/command.c) the model files of the model resources converted so far */
    /* (`forge test`, tools/testdriver.c): the source of the test driver for the parsed program; NULL: none */
    const char* (*testDriver)(struct FcCtx* c, void* state, FcList* program, int firstUserSource);
    void* testDriverState;
    /* the markup generators: the schema of the elements, made on first use (markupdefs.c, markupderive.c) */
    void* markupSchema;
    const char* markupClass;   /* the class (with its namespace) the last markup of a user interface made */
    /* the line maps of the parsed program (preprocessor.c FcLineMap, set by fcParseMultiple): the sources (FcProcessed*) and their number; the files
     * `#include`d into them (FcIncludedFile*), which the line tables name as sources after the program's: lineSourceCount + their index */
    struct FcProcessed** lineSources;
    /* (the analysis of one document in its project, serve_diag.c) only what the last source reports is asked for: the bodies of the members of the other
     * sources are neither checked (typechecker2.c OtherBody) nor compiled - what is wrong in them is not reported anyway */
    bool lastSourceOnly;
    int lineSourceTotal, lineSourceCount;
    FcList* lineIncluded;
    /* a scratch arena (the generator: one chunk, gen/cppgenerator3.c GenerateChunk): while `scratchOn`, fcAlloc allocates there; a list or a dictionary
     * that lives in the arena of the context grows there all the same, and a new text key of such a dictionary is copied into it (util.c, dict.c) */
    struct FcScratch* scratch;
    bool scratchOn;
    struct FcScratch* scratchOwned;   /* (fcScratchNewOwned) */
    /* a region (fcRegionBegin): while set, what fcAlloc makes with the scratch off is made there - freed when the region ends; regionPaused: the region
     * while a cache outside it is filled (fcScratchPause) */
    struct FcScratch* region;
    struct FcScratch* regionPaused;
};

void fcCtxInit(FcCtx* c);

/* the model resources (model/command.c): fcResourceAdded converts a glTF, .fblocks or .fmesh resource into fire's model file when it is
 * added (an error is the preprocessor's); the linker reads every resource through fcResourceRead (malloc'd: the model file of a model, else the file) */
void fcResourceAdded(FcCtx* c, const char* fullPath, const char* name);
uint8_t* fcResourceRead(FcCtx* c, const char* fullPath, size_t* n);
bool fcResourceIsConverted(FcCtx* c, const char* fullPath);   /* (made in memory: a model) */
/* `forge test` (tools/testdriver.c): after ParseMultiple, with c->testDriver set - the top level of the program's files is left out, the driver is
 * parsed as the last source "<tests>" (appended to `processed`); true when it was */
bool fcTestDriverApply(FcCtx* c, FcList* program, FcList* processed, int firstUserSource);
void fcCtxFree(FcCtx* c);

void* fcAlloc(FcCtx* c, size_t n);
/* the scratch arena (FcCtx.scratch): made once, emptied with fcScratchReset (FORGE_ARENA_POISON=1: its blocks are never used again but made
 * inaccessible - a pointer into them that outlives the scratch faults where it is used); fcScratchKeep gives its blocks up without reusing them
 * (an exception may point into them) */
typedef struct FcScratch FcScratch;
FcScratch* fcScratchNew(void);
void fcScratchFree(FcScratch* s);
void fcScratchReset(FcScratch* s);
void fcScratchKeep(FcScratch* s);
bool fcScratchHas(const FcScratch* s, const void* p);
void* fcScratchAllocIn(FcScratch* s, size_t n);   /* (zeroed) */
FcScratch* fcScratchNewOwned(FcCtx* owner);       /* (a scratch that fcCtxFree of `owner` frees) */
void fcScratchFreeOwned(FcScratch* s);             /* (those of a context: the chain) */
bool fcScratchPoison(void);   /* FORGE_ARENA_POISON is set */
void* fcAllocBeside(FcCtx* c, const void* owner, size_t n);   /* memory where `owner` lives: the scratch only when it is there */
const char* fcStrBeside(FcCtx* c, const void* owner, const char* s);
/* a cache of the context's arena (`owner`): what is made for it while the scratch is on goes into the context's arena (Pause .. Resume) */
int fcScratchPause(FcCtx* c, const void* owner);
void fcScratchResume(FcCtx* c, int was);
/* a region of the context (FcCtx.region): NULL when one is there already or the scratch is on; fcRegionEnd frees it (keep: its blocks stay until the
 * context goes) */
FcScratch* fcRegionBegin(FcCtx* c);
void fcRegionEnd(FcCtx* c, FcScratch* r, bool keep);
bool fcRegionHas(const FcCtx* c, const void* p);
void fcScratchReleaseOwned(FcCtx* owner, FcScratch* s);   /* (a scratch of fcScratchNewOwned freed before its context) */
void fcScratchEscape(FcCtx* c, const void* owner, const void* value, const char* what);   /* (poison mode) a value of the scratch stored into memory of the context */
const char* fcStr(FcCtx* c, const char* s);                 /* a copy in the arena */
const char* fcStrN(FcCtx* c, const char* s, size_t n);
const char* fcFmt(FcCtx* c, const char* fmt, ...);          /* printf into the arena */
const char* fcBufDone(FcCtx* c, FcBuf* b);                  /* the buffer's text into the arena, the buffer freed */

FcList* fcListNew(FcCtx* c);
void fcListAdd(FcCtx* c, FcList* l, void* item);
void fcListInsert(FcCtx* c, FcList* l, int at, void* item);
void fcListRemoveAt(FcList* l, int at);
FcList* fcListCopy(FcCtx* c, const FcList* l);
bool fcListHasStr(const FcList* l, const char* s);
#define FC_AT(l, i) ((l)->items[i])

/* texts */
const char* fc8FromU16(FcCtx* c, const uint16_t* u, int n);
int fcU16FromFc8(const char* s, FcU16* out);       /* appends the units of s; returns how many */
int fc8Units(const char* s);                       /* the length of s in UTF-16 units */
void fcOut8(FcBuf* out, const char* s);            /* fc8 as UTF-8 (a lone surrogate: U+FFFD) */
void fcEsc(FcBuf* out, const char* s);             /* "text": printable ASCII as it is, \\ and \", every other UTF-16 unit \uXXXX */
bool fcStartsWith(const char* s, const char* prefix);
bool fcEndsWith(const char* s, const char* suffix);

/* the classes of a UTF-16 unit (unicode.inc) */
bool fcIsLetter(uint16_t c);
bool fcIsDigit(uint16_t c);
bool fcIsLetterOrDigit(uint16_t c);
bool fcIsWhiteSpace(uint16_t c);

/* a text file: UTF-8 with or without a BOM, or UTF-16 with one; U+FFFD for what is no UTF-8 */
bool fcReadText(const char* path, FcU16* out);
void fcSeen(FcCtx* c, const char* path);   /* (FcCtx.fileSeen) `path` is about to be read or looked for */
void fcDecodeText(const uint8_t* b, size_t n, FcU16* out);   /* the same for bytes in memory */

/* exceptions */
#define FC_TRY(ctx) do { FcTry fcTry_; fcTry_.prev = (ctx)->tryTop; (ctx)->tryTop = &fcTry_; if (setjmp(fcTry_.jb) == 0) {
#define FC_CATCH(ctx) (ctx)->tryTop = fcTry_.prev; } else { (ctx)->tryTop = fcTry_.prev;
#define FC_END_TRY } } while (0)
_Noreturn void fcRethrow(FcCtx* c);
extern void (*fcFatal)(const char* what, const char* detail);   /* (util.c; forge serve) */
_Noreturn void fcThrow(FcCtx* c, FcErrKind kind, int line, int column, const char* file, const char* message);

/* diagnostics */
const char* fcCodeOf(FcCtx* c, FcArea area, const char* rawMessage);
void fcDiagLogLine(FcBuf* out, const FcDiagnostic* d);           /* the diagnostic as a line of the log, with '\n' */
FcList* fcDiagnosticsOf(FcCtx* c, const FcError* e, const char* file);   /* the diagnostics of an error */
void fcDeclare(FcCtx* c, FcDeclaredWarning* w);
/* a function that not every build calls (no warning about it) */
#if defined(__GNUC__) || defined(__clang__)
#define FC_LATER __attribute__((unused))
#else
#define FC_LATER
#endif
#define FC_KEYWORD_HINT_TAIL " is a keyword and cannot be a name)"

#endif
