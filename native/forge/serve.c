/* native/forge/serve.c - `forge serve`: the language services as a process (docs/spec/FORGE_SERVE.md).
 * One JSON message per line over stdio. Three threads: the reader (stdin -> the queue of messages; a `cancel` marks a queued request), the main
 * thread (the documents, the projects, the answers to the requests - completion and the other questions run here, on the symbol index, in the
 * order of the messages), the analysis thread (the diagnostics: debounced, latest wins, one at a time, pushed as `diagnostics`).
 *
 *   serve_index.c     the symbol index (token based)
 *   serve_types.c     the type derivation
 *   serve_complete.c  the suggestions and their order
 *   serve_diag.c      the diagnostics: the frontend (linker.c, project/linkplan.c) over the open documents
 *   serve_nav.c       hover, signature, definition, references; outline, folding (serve_refactor.c: rename, move)
 *   serve_markup.c    the completion of markup files
 */

#ifdef _WIN32
#include <windows.h>
#include <process.h>
#include <io.h>
#include <fcntl.h>
typedef CRITICAL_SECTION SvMutex;
typedef CONDITION_VARIABLE SvCond;
static void svMutexInit(SvMutex* m) { InitializeCriticalSection(m); }
static void svLock(SvMutex* m) { EnterCriticalSection(m); }
static void svUnlock(SvMutex* m) { LeaveCriticalSection(m); }
static void svCondInit(SvCond* c) { InitializeConditionVariable(c); }
static void svCondSignal(SvCond* c) { WakeAllConditionVariable(c); }
static void svCondWait(SvCond* c, SvMutex* m, long ms) { SleepConditionVariableCS(c, m, ms < 0 ? INFINITE : (DWORD)ms); }
static int64_t svNowMs(void) { return (int64_t)GetTickCount64(); }
typedef HANDLE SvThread;
static void svThreadStart(SvThread* t, unsigned (__stdcall* fn)(void*), void* arg) { *t = (HANDLE)_beginthreadex(NULL, 0, fn, arg, 0, NULL); }
#define SV_THREAD_FN(name) static unsigned __stdcall name(void* arg)
#define SV_THREAD_RET return 0
#else
#include <pthread.h>
#include <time.h>
#include <sys/time.h>
#if defined(__GLIBC__)
#include <malloc.h>
/* (an analysis of a big project takes a gigabyte and frees it again; glibc keeps it in the arena of the thread - given back, an idle server is small) */
#define svGiveBack() malloc_trim(0)
#endif
typedef pthread_mutex_t SvMutex;
typedef pthread_cond_t SvCond;
static void svMutexInit(SvMutex* m) { pthread_mutex_init(m, NULL); }
static void svLock(SvMutex* m) { pthread_mutex_lock(m); }
static void svUnlock(SvMutex* m) { pthread_mutex_unlock(m); }
static void svCondInit(SvCond* c) { pthread_cond_init(c, NULL); }
static void svCondSignal(SvCond* c) { pthread_cond_broadcast(c); }
static void svCondWait(SvCond* c, SvMutex* m, long ms) {
    if (ms < 0) { pthread_cond_wait(c, m); return; }
    {
        struct timeval now;
        struct timespec until;
        gettimeofday(&now, NULL);
        until.tv_sec = now.tv_sec + ms / 1000;
        until.tv_nsec = (long)now.tv_usec * 1000 + (ms % 1000) * 1000000L;
        if (until.tv_nsec >= 1000000000L) { until.tv_sec++; until.tv_nsec -= 1000000000L; }
        pthread_cond_timedwait(c, m, &until);
    }
}
static int64_t svNowMs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
typedef pthread_t SvThread;
static void svThreadStart(SvThread* t, void* (*fn)(void*), void* arg) { pthread_create(t, NULL, fn, arg); }
#define SV_THREAD_FN(name) static void* name(void* arg)
#define SV_THREAD_RET return NULL
#endif

/* the markup schema (markupdefs.c and markupderive.c) is part of the program: the completion of markup files, too */
#ifdef FM_P
#define SV_HAVE_MARKUP
#endif

#include "serve_index.c"
#include "serve_types.c"
#include "serve_complete.c"
#include "serve_diag.c"

/* ---- texts shared between the threads (immutable, counted under the server's lock) ---- */
typedef struct SvText {
    int refs; int len; uint64_t hash; uint16_t* p;
    char** imports; int nimports; bool importsRead;   /* its `#import` names (read once, by the main thread only) */
    uint64_t declarations;   /* declindex.c fdxDeclarations of it as a source of the markup (svJobGenerate; under the lock); 0: not known */
} SvText;
static SvText* svTextNew(const uint16_t* p, int len) {
    SvText* t = (SvText*)malloc(sizeof *t);
    if (!t) fbOutOfMemory();
    t->refs = 1;
    t->len = len;
    t->imports = NULL; t->nimports = 0; t->importsRead = false; t->declarations = 0;
    t->p = (uint16_t*)malloc(sizeof(uint16_t) * (size_t)(len + 1));
    if (!t->p) fbOutOfMemory();
    if (len) memcpy(t->p, p, sizeof(uint16_t) * (size_t)len);
    t->hash = svHash(p, len);
    return t;
}
static void svTextUnref(SvText* t) {
    int i;
    if (!t || --t->refs != 0) return;
    for (i = 0; i < t->nimports; i++) free(t->imports[i]);
    free(t->imports);
    free(t->p);
    free(t);
}
static char* svDup(const char* s);
/* the `#import` names of a text (FindImportNames), remembered with the text */
static void svTextImports(SvText* t, FcCtx* into, FcList* out) {
    int i;
    if (!t->importsRead) {
        FcCtx* c = svNewCtx();
        FcList* names = svFindImportNames(c, t->p, t->len);
        t->imports = (char**)calloc((size_t)names->count + 1, sizeof(char*));
        for (i = 0; i < names->count; i++) t->imports[i] = svDup((const char*)names->items[i]);
        t->nimports = names->count;
        t->importsRead = true;
        svFreeCtx(c);
    }
    for (i = 0; i < t->nimports; i++) fcListAdd(into, out, t->imports[i]);
}
static SvText* svTextRef(SvText* t) { if (t) t->refs++; return t; }

static char* svDup(const char* s) { size_t n; char* r; if (!s) return NULL; n = strlen(s); r = (char*)malloc(n + 1); if (!r) fbOutOfMemory(); memcpy(r, s, n + 1); return r; }

/* ---- documents and projects ---- */
typedef struct SvPFile { char* path; SvText* text; bool generated; /* a generator's source whose `text` is the script made of it already (the plan of `checkProject`) */
    bool fromDisk; int64_t stamp; /* the text was read from the file (no `text` in the list): it follows the file (svRefreshProjects), `stamp` its time and size then */ } SvPFile;
typedef struct SvPLib { char** names; int nnames; char* import; char* name; char* ns; char** requires; int nrequires; SvPFile* files; int nfiles; char* projectFile; bool inSolution; char** noWarn; int nnoWarn; /* (settings.noWarn of the library) */ } SvPLib;
typedef struct SvProject { char* key; SvPFile* files; int nfiles; SvPLib* libs; int nlibs; bool strict; char* ownImport; char* projectFile; int stamp; char** packages; int npackages; /* the packages the project and its libraries reference */
    char** defines; int ndefines; /* the symbols of its settings (`defines`; `windowclass_instance`): what `#if` sees, as in a build */
    char** noWarn; int nnoWarn; /* the warnings that are not reported for its files (settings.noWarn) */
    SvWidths widths; } SvProject;

#define SV_REMEMBERED 4

/* an analysis that was made: of what (`key`: the texts, the project - svTakeJobIn), its `items` JSON, what it read from the disk */
typedef struct SvRemembered { uint64_t key; char* items; SvSeen seen; } SvRemembered;

typedef struct SvDoc {
    char* path;
    char* project;      /* NULL: alone */
    char* base;
    bool fxml;
    int version;
    SvText* text;
    SvPFile* includes;  /* generated scripts of `#include`d markup (for the index) */
    int nincludes;
    bool includesSet;   /* the client said what the index knows (else: the project's files and imported libraries) */
    /* the index (main thread) */
    SvIndex* index;
    uint64_t indexKey;
    /* the diagnostics (under the lock) */
    bool pending;       /* an analysis is waiting (for the version of the text then) */
    int64_t seq;        /* the request of the newest analysis (every schedule a new one) */
    int64_t deliveredSeq;   /* the request whose result was sent last */
    int64_t due;
    int64_t touched;
    SvRemembered remembered[SV_REMEMBERED];   /* the last analyses (newest first): a tab again, an undo back to a checked text */
} SvDoc;

typedef struct SvMsg { struct SvMsg* next; char* line; int64_t id; bool cancelled; bool eof; } SvMsg;

typedef struct SvServer {
    SvMutex mu;
    SvCond workCond;     /* the analysis thread waits on it */
    SvCond queueCond;    /* the main thread waits for messages */
    SvMutex outMu;
    SvDoc** docs; int ndocs, capDocs;
    SvProject** projects; int nprojects, capProjects;
    SvMsg* qHead; SvMsg* qTail;
    int debounce;
    int64_t clock;
    int64_t epoch;
    bool stopping;
    bool shutdown;
    const char* preludePath;
    const char* storeRoot;
    SvLang lang;         /* the index of the main thread */
    SvLang wlang;        /* the analysis thread's own */
    SvLang clang;        /* the check thread's own (`checkProject`) */
    SvCond checkCond;    /* the check thread waits on it */
    SvCond checkDone;    /* `shutdown` waits on it for the checks still to answer */
    struct SvCheck* cHead; struct SvCheck* cTail; struct SvCheck* cRunning;
    int checksBusy;      /* queued or running */
    struct SvAsk* aHead; struct SvAsk* aTail;   /* `diagnose`: for the analysis thread */
    int asksBusy;        /* queued or running */
    bool forgetW, forgetC;   /* `invalidate`: the imports each thread forgets before its next analysis */
    int64_t refreshed;   /* when the files of the projects were last compared with the disk (svRefreshProjects) */
    struct SvGen* gens;  /* the scripts made of the generators' sources of the projects (svJobGenerate; under the lock) */
    FILE* log;
    int analyses, remembered;
} SvServer;

static void svLog(SvServer* S, const char* fmt, ...) {
    va_list ap;
    if (!S->log) return;
    va_start(ap, fmt);
    vfprintf(S->log, fmt, ap);
    va_end(ap);
    fputc('\n', S->log);
    fflush(S->log);
}

/* ---- the end that is not a request's (docs/spec/FORGE_SERVE.md "Fehler"): what no request can be answered for any more - the memory is gone, an
 * exception without a handler, a fault, the client's end of stdout closed - ends the server with one line on stderr and the exit code 70; never abort()
 * or a signal. A request that fails is answered (`params`, `internal`) and the server goes on. */
#define SV_EXIT_FATAL 70
static FILE* svFatalLog;
static void svFatal(const char* what, const char* detail) {
    fprintf(stderr, "forge serve: fatal: %s%s%s - the server ends\n", what, detail ? ": " : "", detail ? detail : "");
    fflush(stderr);
    if (svFatalLog) { fprintf(svFatalLog, "fatal: %s%s%s\n", what, detail ? ": " : "", detail ? detail : ""); fflush(svFatalLog); }
#ifdef _WIN32
    ExitProcess(SV_EXIT_FATAL);
#else
    _exit(SV_EXIT_FATAL);
#endif
}
#ifdef _WIN32
static LONG WINAPI svFault(EXCEPTION_POINTERS* e) {
    char text[96];
    snprintf(text, sizeof text, "exception 0x%08lX", e && e->ExceptionRecord ? (unsigned long)e->ExceptionRecord->ExceptionCode : 0UL);
    svFatal("a fault in the server", text);
    return EXCEPTION_EXECUTE_HANDLER;
}
static void svFatalSignals(void) { SetUnhandledExceptionFilter(svFault); SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX); }
#else
#include <signal.h>
static void svFault(int sig) {
    /* (only what a signal handler may call: write, _exit) */
    static const char head[] = "forge serve: fatal: a fault in the server (signal ";
    static const char tail[] = ") - the server ends\n";
    char num[8];
    int n = 0, v = sig;
    do { num[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 7);
    if (write(2, head, sizeof head - 1) < 0) { }
    while (n) if (write(2, &num[--n], 1) < 0) { }
    if (write(2, tail, sizeof tail - 1) < 0) { }
    _exit(SV_EXIT_FATAL);
}
static void svFatalSignals(void) {
    static const int sigs[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
    size_t i;
    signal(SIGPIPE, SIG_IGN);   /* (a closed stdout is the write's error below, not a signal) */
    for (i = 0; i < sizeof sigs / sizeof sigs[0]; i++) signal(sigs[i], svFault);
}
#endif

static void svSend(SvServer* S, FcBuf* line) {
    bool ok;
    svLock(&S->outMu);
    ok = fwrite(line->p, 1, line->len, stdout) == line->len;
    ok = fputc('\n', stdout) != EOF && ok;
    ok = fflush(stdout) == 0 && ok;
    svUnlock(&S->outMu);
    if (!ok) svFatal("the answers cannot be written (stdout is closed)", strerror(errno));
}

static void svLangInit(SvLang* L, SvServer* S) {
    memset(L, 0, sizeof *L);
    fcCtxInit(&L->pctx);
    L->preludePath = S->preludePath;
    L->storeRoot = S->storeRoot;
    L->L = (FcLinker*)fcAlloc(&L->pctx, sizeof *L->L);
    L->L->c = &L->pctx;
    L->L->store.root = S->storeRoot;
    fcDictInit(&L->pctx, &L->importedPreludes, FC_KEY_STR);
    fcDictInit(&L->pctx, &L->importKeys, FC_KEY_STR);
    fcDictInit(&L->pctx, &L->projFiles, FC_KEY_STR);
    L->retired = fcListNew(&L->pctx);
}

static bool svSamePath(const char* a, const char* b) {
#ifdef _WIN32
    return svEqIC(a, b);
#else
    return strcmp(a, b) == 0;
#endif
}

/* a path as a key of a set: as it is, on Windows in lower case (svSamePath) */
static const char* svCanonicalKey(FcCtx* t, const char* path) {
#ifdef _WIN32
    char* k = (char*)fcStr(t, path);
    char* q;
    for (q = k; *q; q++) if (*q >= 'A' && *q <= 'Z') *q = (char)(*q - 'A' + 'a');
    return k;
#else
    (void)t;
    return path;
#endif
}

static SvDoc* svFindDoc(SvServer* S, const char* path) {
    int i;
    if (!path) return NULL;
    for (i = 0; i < S->ndocs; i++) if (svSamePath(S->docs[i]->path, path)) return S->docs[i];
    return NULL;
}
static SvProject* svFindProject(SvServer* S, const char* key) {
    int i;
    if (!key) return NULL;
    for (i = 0; i < S->nprojects; i++) if (strcmp(S->projects[i]->key, key) == 0) return S->projects[i];
    return NULL;
}

/* ---- JSON ---- */
static const char* svJStr(FcJson* o, const char* key) { return fcJsonStr(o, key); }
static bool svJNum(FcJson* o, const char* key, double* out) { FcJson* v = fcJsonGet(o, key); if (!v || v->kind != FJ_NUM) return false; *out = v->n; return true; }
static bool svJBool(FcJson* o, const char* key) { FcJson* v = fcJsonGet(o, key); return v && v->kind == FJ_BOOL && v->b; }
static void svJsonEsc(FcBuf* b, const char* s) { if (!s) fcBufStr(b, "null"); else fcEsc(b, s); }

static SvText* svTextFromFc8(const char* s) {
    FcU16 u = {0};
    SvText* t;
    fcU16FromFc8(s, &u);
    t = svTextNew(u.p, u.len);
    fcU16Free(&u);
    return t;
}
static SvText* svTextFromFile(const char* path) {
    FcU16 u = {0};
    SvText* t;
    if (!fcReadText(path, &u)) return svTextNew(NULL, 0);
    t = svTextNew(u.p, u.len);
    fcU16Free(&u);
    return t;
}

static void svReply(SvServer* S, int64_t id, const char* resultJson) {
    FcBuf b = {0};
    fcBufFmt(&b, "{\"id\":%" PRId64 ",\"result\":%s}", id, resultJson);
    svSend(S, &b);
    fcBufFree(&b);
}
static void svReplyError(SvServer* S, int64_t id, const char* code, const char* message) {
    FcBuf b = {0};
    fcBufFmt(&b, "{\"id\":%" PRId64 ",\"error\":{\"code\":\"%s\",\"message\":", id, code);
    svJsonEsc(&b, message);
    fcBufStr(&b, "}}");
    svSend(S, &b);
    fcBufFree(&b);
}

/* the time and size of a file as one number (-1: there is none) */
static int64_t svFileStamp(const char* path) {
    struct stat st;
    if (!pjFileTime(path, &st)) return -1;
    return pjMtimeTicks(&st) * 31 + (int64_t)st.st_size;
}

/* (serve_diag.c SvSeen) the time and size of a file or a folder (-1: there is none) */
static int64_t svSeenStamp(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return pjMtimeTicks(&st) * 31 + (int64_t)st.st_size;
}

/* ---- the analysis thread ---- */
static void svFileList(FcCtx* c, FcJson* arr, SvPFile** out, int* n) {
    int i;
    *out = NULL;
    *n = 0;
    if (!arr || arr->kind != FJ_ARR) return;
    *out = (SvPFile*)calloc((size_t)arr->items->count + 1, sizeof(SvPFile));
    for (i = 0; i < arr->items->count; i++) {
        FcJson* f = (FcJson*)arr->items->items[i];
        /* (an item is {"path","text"?} or a plain path - what `forge plan --json` writes in libraries[].files, docs/spec/FORGE_SERVE.md) */
        const char* path = f && f->kind == FJ_STR ? f->s : fcJsonStr(f, "path");
        const char* text = f && f->kind == FJ_STR ? NULL : fcJsonStr(f, "text");
        if (!path) continue;
        (*out)[*n].path = svDup(path);
        (*out)[*n].fromDisk = !text;
        (*out)[*n].stamp = text ? 0 : svFileStamp(path);
        (*out)[*n].text = text ? svTextFromFc8(text) : svTextFromFile(path);
        (*n)++;
    }
    (void)c;
}
static void svFreeFiles(SvPFile* f, int n) { int i; for (i = 0; i < n; i++) { free(f[i].path); svTextUnref(f[i].text); } free(f); }

/* the open documents as a request saw them (`checkProject` runs on its own thread: the edits sent before it count, later ones do not) */
typedef struct SvSnapDoc { char* path; SvText* text; int version; char* base; } SvSnapDoc;
typedef struct SvSnapshot { SvSnapDoc* docs; int ndocs; } SvSnapshot;
static const SvSnapDoc* svSnapFind(const SvSnapshot* s, const char* path) {
    int i;
    for (i = 0; s && path && i < s->ndocs; i++) if (svSamePath(s->docs[i].path, path)) return &s->docs[i];
    return NULL;
}

/* the text of a file of the project: the open document's (overlay), else what the project says; with a snapshot: the document's then */
static SvText* svOverlayIn(SvServer* S, const SvSnapshot* snap, const SvPFile* f) {
    if (snap) { const SvSnapDoc* sd = svSnapFind(snap, f->path); return sd ? sd->text : f->text; }
    { SvDoc* d = svFindDoc(S, f->path); return d ? d->text : f->text; }
}
static SvText* svOverlay(SvServer* S, const SvPFile* f) { return svOverlayIn(S, NULL, f); }

typedef struct SvJob {
    SvDoc* doc;
    int version;
    int64_t seq;
    char* path;
    char* base;
    SvText* text;
    SvText** others; char** otherPaths; int nothers;
    bool* otherScript;           /* the text is fire already, whatever the path says (SvPFile.generated) */
    bool* libScript;             /* the same for `libTexts` */
    char** libPaths;
    char** packages; int npackages;   /* (the markup of the project is bound against their classes) */
    char** defines; int ndefines;
    FcList* noWarn;              /* (in the job's context) */
    bool generated;              /* svJobGenerate ran */
    SvProject* project;          /* (only the scalar settings are read) */
    bool strict; char* ownImport; char* projectFile;
    SvWidths widths;
    int nlibs;
    SvLib* libs;                 /* built in the job's context */
    SvText** libTexts; int nlibTexts;
    FcCtx* c;
    uint64_t key;
    SvSeen seen;                 /* what the analysis read (svRunJob) */
} SvJob;

/* the codes of settings.noWarn in a context (NULL: none); `key`: they are part of what an analysis is remembered by */
static FcList* svCodeList(FcCtx* c, char** codes, int n, uint64_t* key) {
    FcList* r = NULL;
    int i;
    for (i = 0; i < n; i++) {
        const char* p;
        if (!r) r = fcListNew(c);
        fcListAdd(c, r, (void*)fcStr(c, codes[i]));
        if (key) { for (p = codes[i]; *p; p++) *key = (*key * 1099511628211ULL) ^ (uint64_t)(unsigned char)*p; *key = (*key * 1099511628211ULL) ^ 0x5F; }
    }
    return r;
}
static char** svDupList(const FcList* l, int* n) {
    char** r;
    int i;
    *n = 0;
    r = (char**)calloc((size_t)(l ? l->count : 0) + 1, sizeof(char*));
    if (!r) fbOutOfMemory();
    for (i = 0; l && i < l->count; i++) if (l->items[i]) r[(*n)++] = svDup((const char*)l->items[i]);
    return r;
}
static char** svDupStrs(char** from, int n) {
    char** r = (char**)calloc((size_t)n + 1, sizeof(char*));
    int i;
    if (!r) fbOutOfMemory();
    for (i = 0; i < n; i++) r[i] = svDup(from[i]);
    return r;
}
/* a text into a key (NULL is another one than "") */
static uint64_t svKeyText(uint64_t key, const char* s) {
    if (!s) return key * 1099511628211ULL ^ 0x9E37;
    for (; *s; s++) key = (key ^ (uint8_t)*s) * 1099511628211ULL;
    return (key ^ 0x1F) * 1099511628211ULL;
}

/* the snapshot of an analysis, under the lock; `p`: its project, `snap`: the open documents (NULL: as they are now) */
static SvJob* svTakeJobIn(SvServer* S, SvDoc* d, SvProject* p, const SvSnapshot* snap) {
    SvJob* j = (SvJob*)calloc(1, sizeof *j);
    uint64_t key = d->text->hash ^ ((uint64_t)S->epoch * 0x9E3779B97F4A7C15ULL);
    int i, k, nt = 0;
    j->c = svNewCtx();
    j->doc = d;
    j->version = d->version;
    j->seq = d->seq;
    j->path = svDup(d->path);
    j->base = svDup(d->base);
    j->text = svTextRef(d->text);
    key = svKeyText(svKeyText(key, d->path), d->base);
    if (p) {
        j->strict = p->strict;
        j->ownImport = svDup(p->ownImport);
        j->projectFile = svDup(p->projectFile);
        j->others = (SvText**)calloc((size_t)p->nfiles + 1, sizeof(SvText*));
        j->otherPaths = (char**)calloc((size_t)p->nfiles + 1, sizeof(char*));
        j->otherScript = (bool*)calloc((size_t)p->nfiles + 1, sizeof(bool));
        j->packages = (char**)calloc((size_t)p->npackages + 1, sizeof(char*));
        for (i = 0; i < p->npackages; i++) { j->packages[j->npackages++] = svDup(p->packages[i]); key = svKeyText(key, p->packages[i]); }
        j->defines = (char**)calloc((size_t)p->ndefines + 1, sizeof(char*));
        for (i = 0; i < p->ndefines; i++) { j->defines[j->ndefines++] = svDup(p->defines[i]); key = svKeyText(key, p->defines[i]); }
        j->noWarn = svCodeList(j->c, p->noWarn, p->nnoWarn, &key);
        for (i = 0; i < p->nfiles; i++) {
            SvText* t;
            if (svSamePath(p->files[i].path, d->path)) continue;
            t = svOverlayIn(S, snap, &p->files[i]);
            j->otherScript[j->nothers] = p->files[i].generated && t == p->files[i].text;
            j->others[j->nothers] = svTextRef(t);
            j->otherPaths[j->nothers] = svDup(p->files[i].path);
            j->nothers++;
            key = svKeyText((key * 1099511628211ULL) ^ t->hash, p->files[i].path) + (j->otherScript[j->nothers - 1] ? 1 : 0);
        }
        j->nlibs = p->nlibs;
        j->libs = (SvLib*)fcAlloc(j->c, sizeof(SvLib) * (size_t)(p->nlibs + 1));
        for (i = 0; i < p->nlibs; i++) nt += p->libs[i].nfiles;
        j->libTexts = (SvText**)calloc((size_t)nt + 1, sizeof(SvText*));
        j->libScript = (bool*)calloc((size_t)nt + 1, sizeof(bool));
        j->libPaths = (char**)calloc((size_t)nt + 1, sizeof(char*));
        for (i = 0; i < p->nlibs; i++) {
            SvPLib* pl = &p->libs[i];
            SvLib* l = &j->libs[i];
            l->names = fcListNew(j->c);
            for (k = 0; k < pl->nnames; k++) { fcListAdd(j->c, l->names, (void*)fcStr(j->c, pl->names[k])); key = svKeyText(key, pl->names[k]); }
            l->import = fcStr(j->c, pl->import);
            l->name = fcStr(j->c, pl->name);
            l->ns = fcStr(j->c, pl->ns);
            l->requires = fcListNew(j->c);
            for (k = 0; k < pl->nrequires; k++) { fcListAdd(j->c, l->requires, (void*)fcStr(j->c, pl->requires[k])); key = svKeyText(key, pl->requires[k]); }
            l->projectFile = fcStr(j->c, pl->projectFile);
            key = svKeyText(svKeyText(svKeyText(svKeyText(key, pl->import), pl->name), pl->ns), pl->projectFile);
            l->noWarn = svCodeList(j->c, pl->noWarn, pl->nnoWarn, &key);
            l->nfiles = pl->nfiles;
            l->files = (SvFile*)fcAlloc(j->c, sizeof(SvFile) * (size_t)(pl->nfiles + 1));
            for (k = 0; k < pl->nfiles; k++) {
                SvText* t = svTextRef(svOverlayIn(S, snap, &pl->files[k]));
                j->libScript[j->nlibTexts] = pl->files[k].generated && t == pl->files[k].text;
                j->libPaths[j->nlibTexts] = svDup(pl->files[k].path);
                j->libTexts[j->nlibTexts++] = t;
                l->files[k].path = fcStr(j->c, pl->files[k].path);
                l->files[k].text = t->p;
                l->files[k].len = t->len;
                key = svKeyText((key * 1099511628211ULL) ^ t->hash, pl->files[k].path) + (j->libScript[j->nlibTexts - 1] ? 1 : 0);
            }
        }
        key = svKeyText(svKeyText(key, p->ownImport), p->projectFile);
        key = key * 1099511628211ULL ^ (p->strict ? 0x5555 : 0xAAAA);
        j->widths = p->widths;
        {
            const int all[7] = { p->widths.intWidth, p->widths.floatWidth, p->widths.arrayWidth, p->widths.targetInt, p->widths.targetFloat, p->widths.targetArray, p->widths.targetWord };
            for (i = 0; i < 7; i++) key = key * 1099511628211ULL ^ (uint64_t)(uint32_t)all[i];
        }
    }
    j->key = key;
    return j;
}
static SvJob* svTakeJob(SvServer* S, SvDoc* d) { return svTakeJobIn(S, d, svFindProject(S, d->project), NULL); }
static void svFreeJob(SvJob* j) {
    int i;
    svTextUnref(j->text);
    for (i = 0; i < j->nothers; i++) { svTextUnref(j->others[i]); free(j->otherPaths[i]); }
    for (i = 0; i < j->nlibTexts; i++) { svTextUnref(j->libTexts[i]); free(j->libPaths[i]); }
    for (i = 0; i < j->npackages; i++) free(j->packages[i]);
    for (i = 0; i < j->ndefines; i++) free(j->defines[i]);
    free(j->defines);
    free(j->others); free(j->otherPaths); free(j->libTexts); free(j->otherScript); free(j->libScript); free(j->libPaths); free(j->packages);
    free(j->path); free(j->base); free(j->ownImport); free(j->projectFile);
    svFreeCtx(j->c);
    svSeenFree(&j->seen);
    free(j);
}

/* the `items` of a list of diagnostics */
static void svDiagItems(FcBuf* b, FcList* diags) {
    int i;
    fcBufChar(b, '[');
    for (i = 0; diags && i < diags->count; i++) {
        const FcDiagnostic* d = (const FcDiagnostic*)diags->items[i];
        if (i) fcBufChar(b, ',');
        fcBufFmt(b, "{\"line\":%d,\"column\":%d,\"severity\":\"%s\",\"code\":", d->line, d->column, d->severity == FC_SEV_WARNING ? "warning" : "error");
        svJsonEsc(b, d->code);
        fcBufStr(b, ",\"message\":");
        svJsonEsc(b, d->message);
        fcBufStr(b, ",\"file\":");
        svJsonEsc(b, d->file);
        fcBufChar(b, '}');
    }
    fcBufChar(b, ']');
}

/* runs the analysis of a job; returns the `items` (malloc'd) */
static void svJobGenerate(SvServer* S, SvJob* j);
static char* svRunJob(SvServer* S, SvLang* lang, SvJob* j) {
    SvAnalysisIn in;
    SvFile* others = (SvFile*)fcAlloc(j->c, sizeof(SvFile) * (size_t)(j->nothers + 1));
    FcList* diags;
    FcBuf b = {0};
    FcCtx* saved;
    char* r;
    int i;
    svJobGenerate(S, j);   /* (a `.fxml` among the files is the script its generator makes of it, as in a build) */
    for (i = 0; i < j->nothers; i++) { others[i].path = fcStr(j->c, j->otherPaths[i]); others[i].text = j->others[i]->p; others[i].len = j->others[i]->len; }
    memset(&in, 0, sizeof in);
    in.text = j->text->p;
    in.len = j->text->len;
    in.base = j->base;
    in.path = j->path;
    in.noWarn = j->noWarn;
    in.defines = j->defines;
    in.ndefines = j->ndefines;
    in.others = others;
    in.nothers = j->nothers;
    in.libs = j->libs;
    in.nlibs = j->nlibs;
    in.hasPlan = j->libs != NULL;
    in.strict = j->strict;
    in.ownImport = j->ownImport;
    in.projectFile = j->projectFile;
    in.widths = j->widths;
    in.seen = &j->seen;
    saved = lang->tmp;   /* (the main thread's of the request, kept) */
    lang->tmp = svNewCtx();
    diags = svAnalyzeInProject(j->c, lang, S->preludePath, S->storeRoot, &in);
    svFreeCtx(lang->tmp);
    lang->tmp = saved;
    fcBufStr(&b, "");
    svDiagItems(&b, diags);
    r = svDup(b.p);
    fcBufFree(&b);
    return r;
}

#ifndef svGiveBack
#define svGiveBack() ((void)0)
#endif

/* The `items` of an analysis of these texts that was made already (NULL: none): the same key, and what it read from the disk is as it was (under the lock). */
static char* svRecall(SvServer* S, SvDoc* d, const SvJob* j) {
    int i;
    for (i = 0; d && i < SV_REMEMBERED; i++)
        if (d->remembered[i].items && d->remembered[i].key == j->key && svSeenSame(&d->remembered[i].seen)) { S->remembered++; return svDup(d->remembered[i].items); }
    return NULL;
}
static void svRememberedFree(SvRemembered* r) { free(r->items); r->items = NULL; svSeenFree(&r->seen); }
/* (under the lock) the analysis of `j` is the newest one of `d`; it takes what `j` has seen */
static void svRemember(SvDoc* d, SvJob* j, const char* items) {
    int k;
    svRememberedFree(&d->remembered[SV_REMEMBERED - 1]);
    for (k = SV_REMEMBERED - 1; k > 0; k--) d->remembered[k] = d->remembered[k - 1];
    d->remembered[0].key = j->key;
    d->remembered[0].items = svDup(items);
    d->remembered[0].seen = j->seen;
    memset(&j->seen, 0, sizeof j->seen);
}

/* `diagnose` of texts that no remembered analysis has: the snapshot of the request, for the analysis thread */
typedef struct SvAsk { struct SvAsk* next; int64_t id; SvJob* job; bool cancelled; } SvAsk;
static void svReplyDiagnose(SvServer* S, int64_t id, int version, const char* items) {
    FcBuf b = {0};
    fcBufFmt(&b, "{\"version\":%d,\"items\":%s}", version, items);
    svReply(S, id, b.p);
    fcBufFree(&b);
}

SV_THREAD_FN(svAnalysisThread) {
    SvServer* S = (SvServer*)arg;
    svLock(&S->mu);
    while (!S->stopping) {
        int64_t now = svNowMs(), wait = -1;
        SvDoc* best = NULL;
        SvAsk* ask = S->aHead;
        int i;
        for (i = 0; i < S->ndocs && !ask; i++) {
            SvDoc* d = S->docs[i];
            if (!d->pending || d->fxml) continue;
            if (d->due <= now) { if (!best || d->touched > best->touched) best = d; }
            else if (wait < 0 || d->due - now < wait) wait = d->due - now;
        }
        if (!best && !ask) { svCondWait(&S->workCond, &S->mu, (long)wait); continue; }
        if (S->forgetW) { S->forgetW = false; svForgetImports(&S->wlang); }
        {
            SvJob* j;
            SvDoc* d;
            int64_t started = svNowMs();
            char* items;
            bool fromMemory;
            if (ask) {   /* (a request first: somebody waits for it) */
                S->aHead = ask->next;
                if (!S->aHead) S->aTail = NULL;
                j = ask->job;
                d = svFindDoc(S, j->path);
            } else {
                j = svTakeJob(S, best);
                d = best;
                best->pending = false;
            }
            if (ask && ask->cancelled) { items = NULL; fromMemory = true; }
            else {
                items = svRecall(S, d, j);
                fromMemory = items != NULL;
            }
            if (!fromMemory) {
                svUnlock(&S->mu);
                items = svRunJob(S, &S->wlang, j);
                svLock(&S->mu);
                S->analyses++;
            }
            /* the document may be closed meanwhile (and another one opened with its path); a result older than the one sent is dropped */
            if (ask) d = svFindDoc(S, j->path);
            else {
                for (i = 0; i < S->ndocs; i++) if (S->docs[i] == j->doc) break;
                d = i < S->ndocs ? j->doc : NULL;
            }
            if (d && !fromMemory) svRemember(d, j, items);
            if (ask) {
                if (items) svReplyDiagnose(S, ask->id, j->version, items);
                else svReplyError(S, ask->id, "cancelled", "cancelled");
                free(ask);
                S->asksBusy--;
                svCondSignal(&S->checkDone);
            } else if (d && j->seq > d->deliveredSeq) {
                FcBuf b = {0};
                d->deliveredSeq = j->seq;
                fcBufStr(&b, "{\"method\":\"diagnostics\",\"params\":{\"path\":");
                svJsonEsc(&b, d->path);
                fcBufFmt(&b, ",\"version\":%d,\"stale\":%s,\"ms\":%d,\"items\":%s}}", j->version, j->seq < d->seq ? "true" : "false", fromMemory ? 0 : (int)(svNowMs() - started), items);
                svSend(S, &b);
                fcBufFree(&b);
            }
            free(items);
            svFreeJob(j);
            if (!fromMemory) { svUnlock(&S->mu); svGiveBack(); svLock(&S->mu); }
        }
    }
    svUnlock(&S->mu);
    SV_THREAD_RET;
}

static void svSchedule(SvServer* S, SvDoc* d) {
    if (d->fxml) return;
    d->pending = true;
    d->seq = ++S->clock;
    d->due = svNowMs() + S->debounce;
    d->touched = d->seq;
    svCondSignal(&S->workCond);
}

/* ---- the reader thread ---- */
static int64_t svPeekId(const char* line) {
    const char* p = strstr(line, "\"id\"");
    if (!p) return -1;
    p += 4;
    while (*p == ' ' || *p == ':') p++;
    return isdigit((unsigned char)*p) ? strtoll(p, NULL, 10) : -1;
}

static void svCancelCheck(SvServer* S, int64_t id);
SV_THREAD_FN(svReaderThread) {
    SvServer* S = (SvServer*)arg;
    FcBuf line = {0};
    int ch;
    for (;;) {
        SvMsg* m;
        bool eof = false;
        line.len = 0;
        while ((ch = fgetc(stdin)) != EOF && ch != '\n') fcBufChar(&line, (char)ch);
        if (ch == EOF && line.len == 0) eof = true;
        fcBufChar(&line, 0);
        if (!eof && line.len <= 1) continue;
        m = (SvMsg*)calloc(1, sizeof *m);
        m->eof = eof;
        m->line = eof ? NULL : svDup(line.p);
        m->id = eof ? -1 : svPeekId(line.p);
        svLock(&S->mu);
        /* `cancel`: a request still in the queue is answered with `cancelled` */
        if (!eof && strstr(line.p, "\"method\":\"cancel\"")) {
            const char* params = strstr(line.p, "\"params\"");
            int64_t id = params ? svPeekId(params) : -1;
            SvMsg* q;
            for (q = S->qHead; q; q = q->next) if (q->id == id && id >= 0) q->cancelled = true;
            svCancelCheck(S, id);   /* (a check queued for, or running on, the check thread) */
        }
        if (S->qTail) S->qTail->next = m; else S->qHead = m;
        S->qTail = m;
        svCondSignal(&S->queueCond);
        svUnlock(&S->mu);
        if (eof) break;
    }
    fcBufFree(&line);
    SV_THREAD_RET;
}

/* ---- the index of a document (main thread) ---- */
static SvText* svGenLast(SvServer* S, const char* path);
static bool pjIsMarkupFile(const char* path);
/* the text of a file of a project for the index: a generator's source (`.fxml`) is the script made of it last (svJobGenerate; `*held`: a reference to give
 * back under the lock), NULL before the first analysis made it - the index then does without the file, it never reads markup as fire */
static SvText* svIndexText(SvServer* S, const SvPFile* f, SvText** held) {
    *held = NULL;
    if (!pjIsMarkupFile(f->path)) return svOverlay(S, f);
    if (f->generated && !svFindDoc(S, f->path)) return f->text;
    *held = svGenLast(S, f->path);
    return *held;
}
/* the files around a document for its index (the texts in `held` are released by svReleaseHeld) */
static SvFile* svFilesAround(SvServer* S, SvDoc* d, int* count, uint64_t* hash, SvText*** heldOut, int* nheldOut);
static void svReleaseHeld(SvServer* S, SvText** held, int nheld) {
    int i;
    if (nheld <= 0) return;
    svLock(&S->mu);
    for (i = 0; i < nheld; i++) svTextUnref(held[i]);
    svUnlock(&S->mu);
}
static SvIndex* svDocIndex(SvServer* S, SvDoc* d) {
    SvText** held;
    uint64_t key;
    int n, nheld;
    SvFile* files = svFilesAround(S, d, &n, &key, &held, &nheld);
    if (!(d->index && d->indexKey == key)) {
        if (d->index) svIndexFree(&S->lang, d->index);
        d->index = svBuild(&S->lang, d->text->p, d->text->len, NULL, files, n);   /* (it copies the texts of the files it indexes: svIndexOfProjectFile) */
        d->indexKey = key;
    }
    svReleaseHeld(S, held, nheld);
    return d->index;
}
/* the index in which the expression in the `{ }` of a `$"..."` at `offset` is code (NULL: the offset is in no such place, *text: in a comment or a string);
 * the caller frees it with svIndexFree */
static SvIndex* svHoleIndex(SvServer* S, SvDoc* d, int offset, bool* text) {
    SvText** held;
    SvFile* files;
    SvIndex* x;
    uint64_t key;
    int n, nheld, hole, end;
    *text = svInTextAt(d->text->p, d->text->len, offset, &hole, &end);
    if (*text || hole < 0) return NULL;
    files = svFilesAround(S, d, &n, &key, &held, &nheld);
    x = svBuild(&S->lang, svHoleText(S->lang.tmp, d->text->p, d->text->len, hole, end, offset), d->text->len, NULL, files, n);
    svReleaseHeld(S, held, nheld);
    return x;
}
static SvFile* svFilesAround(SvServer* S, SvDoc* d, int* count, uint64_t* hash, SvText*** heldOut, int* nheldOut) {
    SvProject* p = svFindProject(S, d->project);
    SvFile* files;
    SvText** held = NULL;
    int nheld = 0;
    int n = 0, cap, i, k;
    uint64_t key;
    FcList* imports;
    /* (no lock: the documents and projects change only on this thread) */
    key = d->text->hash;
    if (d->includesSet) p = NULL;   /* (the client's list instead of the project's) */
    cap = (p ? p->nfiles : 0) + d->nincludes + 1;
    if (p) for (i = 0; i < p->nlibs; i++) cap += p->libs[i].nfiles;
    files = (SvFile*)fcAlloc(S->lang.tmp, sizeof(SvFile) * (size_t)cap);
    held = (SvText**)fcAlloc(S->lang.tmp, sizeof(SvText*) * (size_t)cap);
    if (p) {
        /* ProjectFilesFor: the other files, then the files of the libraries the program imports */
        imports = fcListNew(S->lang.tmp);
        svTextImports(d->text, S->lang.tmp, imports);
        for (i = 0; i < p->nfiles; i++) {
            SvText* t;
            SvText* h;
            if (svSamePath(p->files[i].path, d->path)) continue;
            t = svIndexText(S, &p->files[i], &h);
            if (h) held[nheld++] = h;
            if (!t) continue;
            files[n].path = fcStr(S->lang.tmp, p->files[i].path); files[n].text = t->p; files[n].len = t->len;
            n++;
            svTextImports(t, S->lang.tmp, imports);
            key = (key * 1099511628211ULL) ^ t->hash;
        }
        for (i = 0; i < p->nlibs; i++) {
            bool imported = false;
            for (k = 0; k < imports->count; k++) if (svEqIC((const char*)imports->items[k], p->libs[i].import)) imported = true;
            if (!imported) continue;
            for (k = 0; k < p->libs[i].nfiles; k++) {
                SvText* h;
                SvText* t = svIndexText(S, &p->libs[i].files[k], &h);
                if (h) held[nheld++] = h;
                if (!t) continue;
                files[n].path = fcStr(S->lang.tmp, p->libs[i].files[k].path); files[n].import = p->libs[i].import; files[n].ns = p->libs[i].ns; files[n].text = t->p; files[n].len = t->len;
                n++;
                key = (key * 1099511628211ULL) ^ t->hash;
            }
        }
    }
    for (i = 0; i < d->nincludes; i++) {
        files[n].path = fcStr(S->lang.tmp, d->includes[i].path); files[n].text = d->includes[i].text->p; files[n].len = d->includes[i].text->len;
        n++;
        key = (key * 1099511628211ULL) ^ d->includes[i].text->hash;
    }
    key ^= (uint64_t)S->epoch * 0x9E3779B97F4A7C15ULL;
    *count = n; *hash = key; *heldOut = held; *nheldOut = nheld;
    return files;
}

/* ---- the messages ---- */
static void svDocFree(SvServer* S, SvDoc* d) {
    if (d->index) svIndexFree(&S->lang, d->index);
    svTextUnref(d->text);
    svFreeFiles(d->includes, d->nincludes);
    { int k; for (k = 0; k < SV_REMEMBERED; k++) svRememberedFree(&d->remembered[k]); }
    free(d->path); free(d->project); free(d->base);
    free(d);
}

/* The widths of a project: its settings (FC_NULL_INT and 0: not set), and those of the target its build is for when that is a native one (the engine and the
 * target of its settings, else those of the fire.native.json beside the project file) - a target that is not known is told by the build. */
static SvWidths svWidthsOf(int intWidth, int floatWidth, int arrayWidth, const char* engine, const char* targetName, const char* projectFile) {
    SvWidths w;
    FcCtx* c = svNewCtx();
    memset(&w, 0, sizeof w);
    if (intWidth == 16 || intWidth == 32 || intWidth == 64) w.intWidth = intWidth;
    if (floatWidth == 32 || floatWidth == 64) w.floatWidth = floatWidth;
    if (arrayWidth == FC_ARRAY_NATIVE || arrayWidth == 32 || arrayWidth == 64) w.arrayWidth = arrayWidth;
    FC_TRY(c) {
        NbConfig* config = projectFile ? nbConfigFindFor(c, projectFile) : nbConfigNew(c);
        const char* chosen = pjChooseEngine(c, NULL, engine ? engine : config->engine, targetName, config, NULL);
        if (chosen && streq0(chosen, "native")) {
            const FgTarget* t = nbResolveTarget(c, config, targetName);
            w.targetInt = t->intWidth; w.targetFloat = t->floatWidth; w.targetArray = t->arrayWidth; w.targetWord = t->wordWidth;
        }
    } FC_CATCH(c) { } FC_END_TRY;
    svFreeCtx(c);
    return w;
}
static void svProjectFree(SvProject* p) {
    int i, k;
    svFreeFiles(p->files, p->nfiles);
    for (i = 0; i < p->nlibs; i++) {
        SvPLib* l = &p->libs[i];
        for (k = 0; k < l->nnames; k++) free(l->names[k]);
        for (k = 0; k < l->nrequires; k++) free(l->requires[k]);
        for (k = 0; k < l->nnoWarn; k++) free(l->noWarn[k]);
        free(l->noWarn);
        free(l->names); free(l->requires); free(l->import); free(l->name); free(l->ns); free(l->projectFile);
        svFreeFiles(l->files, l->nfiles);
    }
    for (i = 0; i < p->npackages; i++) free(p->packages[i]);
    free(p->packages);
    for (i = 0; i < p->ndefines; i++) free(p->defines[i]);
    free(p->defines);
    for (i = 0; i < p->nnoWarn; i++) free(p->noWarn[i]);
    free(p->noWarn);
    free(p->libs); free(p->key); free(p->ownImport); free(p->projectFile);
    free(p);
}

static char** svStrArray(FcJson* arr, int* n) {
    char** r;
    int i;
    *n = 0;
    if (!arr || arr->kind != FJ_ARR) return NULL;
    r = (char**)calloc((size_t)arr->items->count + 1, sizeof(char*));
    for (i = 0; i < arr->items->count; i++) {
        FcJson* v = (FcJson*)arr->items->items[i];
        if (v->kind == FJ_STR) r[(*n)++] = svDup(v->s);
    }
    return r;
}

/* the package references of a `project` message (`packages`: names, `name@version`, `github:owner/repo`; or the objects of a plan: {"package","version"}) added to the project's */
static void svAddPackages(SvProject* p, FcJson* arr) {
    int i;
    if (!arr || arr->kind != FJ_ARR) return;
    for (i = 0; i < arr->items->count; i++) {
        FcJson* v = (FcJson*)arr->items->items[i];
        const char* name = v->kind == FJ_STR ? v->s : v->kind == FJ_OBJ ? svJStr(v, "package") : NULL;
        const char* version = v->kind == FJ_OBJ ? svJStr(v, "version") : NULL;
        char* spec;
        int k;
        if (!name || !*name) continue;
        if (version && *version && !strchr(name, '@')) { spec = (char*)malloc(strlen(name) + strlen(version) + 2); sprintf(spec, "%s@%s", name, version); } else spec = svDup(name);
        for (k = 0; k < p->npackages; k++) if (strcmp(p->packages[k], spec) == 0) break;
        if (k < p->npackages) { free(spec); continue; }
        p->packages = (char**)realloc(p->packages, sizeof(char*) * (size_t)(p->npackages + 1));
        p->packages[p->npackages++] = spec;
    }
}

/* every document of the project (or every document) is checked again */
static void svRescheduleProject(SvServer* S, const char* key) {
    int i;
    for (i = 0; i < S->ndocs; i++) if (!key || (S->docs[i]->project && strcmp(S->docs[i]->project, key) == 0)) svSchedule(S, S->docs[i]);
}
/* a change of a document that is a file of a project: the other documents of that project see it */
static void svRescheduleDependents(SvServer* S, SvDoc* changed) {
    int i, k, f;
    for (i = 0; i < S->nprojects; i++) {
        SvProject* p = S->projects[i];
        bool member = false;
        for (f = 0; f < p->nfiles && !member; f++) if (svSamePath(p->files[f].path, changed->path)) member = true;
        for (k = 0; k < p->nlibs && !member; k++) for (f = 0; f < p->libs[k].nfiles; f++) if (svSamePath(p->libs[k].files[f].path, changed->path)) member = true;
        if (!member) continue;
        for (k = 0; k < S->ndocs; k++) if (S->docs[k] != changed && S->docs[k]->project && strcmp(S->docs[k]->project, p->key) == 0) {
            SvDoc* d = S->docs[k];
            /* (after the document typed in: it keeps the first place) */
            d->pending = true;
            d->seq = ++S->clock;
            d->due = svNowMs() + S->debounce;
            d->touched = changed->touched - 1;
        }
    }
    svCondSignal(&S->workCond);
}

/* The files of the projects follow the disk (docs/spec/FORGE_SERVE.md "Dokumente und Kontext"): a file the client named by its path only was read when the
 * `project` message came; one that changed since - saved and closed in the editor, written by git, a tool, a generator - is read again, as a build reads
 * it, and the open documents of its projects are checked again. Compared by time and size, at most every SV_REFRESH_MS (`force`: now - a document was
 * closed, a check was asked for). On the main thread (the projects change only there), under the lock. */
#define SV_REFRESH_MS 400
static void svRefreshProjects(SvServer* S, bool force) {
    int64_t now = svNowMs();
    int i, k, f;
    if (!force && S->refreshed && now - S->refreshed < SV_REFRESH_MS) return;
    S->refreshed = now;
    for (i = 0; i < S->nprojects; i++) {
        SvProject* p = S->projects[i];
        bool changed = false;
        for (k = -1; k < p->nlibs; k++) {
            SvPFile* files = k < 0 ? p->files : p->libs[k].files;
            int n = k < 0 ? p->nfiles : p->libs[k].nfiles;
            for (f = 0; f < n; f++) {
                int64_t stamp;
                if (!files[f].fromDisk) continue;
                stamp = svFileStamp(files[f].path);
                if (stamp == files[f].stamp) continue;
                files[f].stamp = stamp;
                svTextUnref(files[f].text);
                files[f].text = svTextFromFile(files[f].path);
                changed = true;
            }
        }
        if (changed) { p->stamp = (int)++S->clock; svRescheduleProject(S, p->key); }
    }
}

/* applies `edits` to a text; false when they do not fit */
static bool svApplyEdits(FcJson* edits, const SvText* text, FcU16* out) {
    int i;
    fcU16Put(out, text->p, text->len);
    for (i = 0; i < edits->items->count; i++) {
        FcJson* e = (FcJson*)edits->items->items[i];
        double off, rem;
        const char* ins = fcJsonStr(e, "text");
        FcU16 u = {0};
        int o, r, n;
        if (!svJNum(e, "offset", &off) || !svJNum(e, "removed", &rem)) return false;
        o = (int)off; r = (int)rem;
        if (o < 0 || r < 0 || o + r > out->len) return false;
        n = ins ? fcU16FromFc8(ins, &u) : 0;
        {
            int tail = out->len - o - r, need = out->len - r + n;
            if (need > out->cap) {
                out->p = (uint16_t*)realloc(out->p, sizeof(uint16_t) * (size_t)(need + 16));
                if (!out->p) fbOutOfMemory();
                out->cap = need + 16;
            }
            memmove(out->p + o + n, out->p + o + r, sizeof(uint16_t) * (size_t)tail);
            if (n) memcpy(out->p + o, u.p, sizeof(uint16_t) * (size_t)n);
            out->len = need;
        }
        fcU16Free(&u);
    }
    return true;
}

static void svDefaultBase(SvDoc* d, FcCtx* t) {
    if (!d->base) d->base = svDup(fcDirectoryName(t, fcFullPath(t, ".", d->path)));
}

/* `completion` */
static void svCompletionResult(SvServer* S, SvDoc* d, int offset, FcBuf* b) {
    bool text;
    SvIndex* hole = svHoleIndex(S, d, offset, &text);
    SvIndex* x = hole ? hole : svDocIndex(S, d);
    int replaceStart, i;
    FcList* items;
    if (text) { fcBufFmt(b, "{\"replaceStart\":%d,\"items\":[]}", offset); return; }
    items = svGetSuggestions(&S->lang, x, offset, &replaceStart);
    fcBufFmt(b, "{\"replaceStart\":%d,\"items\":[", replaceStart);
    for (i = 0; i < items->count; i++) {
        SvItem* it = (SvItem*)items->items[i];
        if (i) fcBufChar(b, ',');
        fcBufStr(b, "{\"text\":");
        svJsonEsc(b, it->text);
        fcBufFmt(b, ",\"kind\":\"%s\",\"score\":%.9g", svItemKindNames[it->kind], (double)it->score);
        if (it->detail) { fcBufStr(b, ",\"detail\":"); svJsonEsc(b, it->detail); }
        if (it->doc) { fcBufStr(b, ",\"doc\":"); svJsonEsc(b, it->doc); }
        fcBufChar(b, '}');
    }
    fcBufStr(b, "]}");
    if (hole) svIndexFree(&S->lang, hole);
}

static void svCapabilities(FcBuf* b) {
    fcBufStr(b, "[\"diagnostics\",\"completion\",\"hover\",\"signature\",\"definition\",\"references\",\"symbols\",\"folding\",\"declarations\",\"namespaceName\",\"inactive\",\"preludeSource\",\"tests\",\"checkProject\",\"generate\",\"format\",\"referencesProject\",\"rename\",\"locals\",\"hierarchy\",\"globals\",\"renameRefusal\",\"refactor\"");
#ifdef SV_HAVE_MARKUP
    fcBufStr(b, ",\"markupCompletion\",\"markupModel\",\"markupElements\"");
#endif
    fcBufChar(b, ']');
}

/* serve_nav.c, serve_markup.c */
static void svNavRequest(SvServer* S, SvDoc* d, const char* method, int offset, FcJson* params, FcBuf* b);
static bool svInactiveSymbols(FcCtx* t, FcJson* params, FcList* symbols);
static void svPreludeSourceResult(SvServer* S, const char* name, FcBuf* b);
static void svMarkupCompletion(SvServer* S, SvDoc* d, int offset, FcBuf* b);
static void svMarkupCompletionIn(SvServer* S, const uint16_t* text, int n, int offset, FcBuf* b, FcList* sources);
static void svMarkupModel(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc);
static void svMarkupAttributes(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc);
static void svMarkupElements(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc);
static bool svIsNewName(const char* s);
static bool svIsNamespaceName(const char* s);
static bool svScopeParamsOk(FcJson* params);

/* `tests` (the test explorer of spark): the methods with [Test] of the classes of one file, found by parsing only - its
 * `#include` lines left out (blank, so the lines stay), nothing compiled or run. params: `path`, `text?` (else the file is read). Result:
 * {"tests":[{"class","method","title","description","line","parameters"}],"problems":["<file>: <message>"]} - a file that does not parse has no tests and a problem. */
static void svTestsCollect(FcCtx* c, FcList* stmts, FcBuf* b, bool* first) {
    int i, k;
    for (i = 0; i < stmts->count; i++) {
        const FcStmt* s = (const FcStmt*)stmts->items[i];
        if (s->kind == SK_NamespaceDecl) { svTestsCollect(c, ((const FcNamespaceDecl*)s)->members, b, first); continue; }
        if (s->kind != SK_ClassDecl) continue;
        {
            const FcClassDecl* cls = (const FcClassDecl*)s;
            for (k = 0; cls->members && k < cls->members->count; k++) {
                const FcStmt* ms = (const FcStmt*)cls->members->items[k];
                const FcMethodDecl* m;
                const FcAttributeDecl* test;
                const char* title;
                const char* description;
                if (ms->kind != SK_MethodDecl) continue;
                m = (const FcMethodDecl*)ms;
                if (!(test = tdFirst(m, "Test"))) continue;
                title = tdStringArg(test, 0);
                description = tdStringArg(test, 1);
                if (!*first) fcBufChar(b, ',');
                *first = false;
                fcBufStr(b, "{\"class\":"); fcEsc(b, cls->name);
                fcBufStr(b, ",\"method\":"); fcEsc(b, m->name);
                fcBufStr(b, ",\"title\":"); fcEsc(b, title ? title : m->name);
                fcBufStr(b, ",\"description\":"); fcEsc(b, description ? description : "");
                fcBufFmt(b, ",\"line\":%d,\"parameters\":%s}", ms->line, tdParamCount(m) > 0 ? "true" : "false");
            }
        }
    }
}
static void svTestsResult(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc) {
    const char* path = params ? svJStr(params, "path") : NULL;
    const char* text = params ? svJStr(params, "text") : NULL;
    const char* name;
    FcCtx t;
    FcU16 src = {0};
    bool first = true;
    (void)S;
    if (!path) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
    name = strrchr(path, '/');
    name = name ? name + 1 : path;
    fcBufStr(b, "{\"tests\":[");
    if (fcEndsWith(path, ".fxml") || fcEndsWith(path, ".biscuit") || fcEndsWith(path, ".fdata")) { fcBufStr(b, "],\"problems\":[]}"); return; }   /* (the markup has no tests) */
    if (text) fcU16FromFc8(text, &src);
    else if (!fcReadText(path, &src)) {
        fcBufStr(b, "],\"problems\":[");
        { FcCtx e; fcCtxInit(&e); fcEsc(b, fcFmt(&e, "%s: cannot read the file", name)); fcCtxFree(&e); }
        fcBufStr(b, "]}");
        return;
    }
    fcCtxInit(&t);
    {
        /* the cheap answer for most files: no "[Test" */
        static const uint16_t needle[] = { '[', 'T', 'e', 's', 't' };
        bool has = false;
        int i, j, n = src.len;
        uint16_t* u = (uint16_t*)fcAlloc(&t, sizeof(uint16_t) * (size_t)(n + 1));
        for (i = 0; i + 5 <= n && !has; i++) { for (j = 0; j < 5 && src.p[i + j] == needle[j]; j++) {} if (j == 5) has = true; }
        if (has) {
            /* the #include lines blank (the line numbers stay those of the file) */
            int start = 0;
            if (n) memcpy(u, src.p, sizeof(uint16_t) * (size_t)n);
            for (i = 0; i <= n; i++) {
                if (i == n || u[i] == '\n') {
                    int a = start;
                    while (a < i && (u[a] == ' ' || u[a] == '\t')) a++;
                    if (i - a >= 8 && u[a] == '#' && u[a + 1] == 'i' && u[a + 2] == 'n' && u[a + 3] == 'c' && u[a + 4] == 'l' && u[a + 5] == 'u' && u[a + 6] == 'd' && u[a + 7] == 'e'
                        && (a + 8 == i || !(u[a + 8] == '_' || (u[a + 8] >= 'a' && u[a + 8] <= 'z') || (u[a + 8] >= 'A' && u[a + 8] <= 'Z') || (u[a + 8] >= '0' && u[a + 8] <= '9'))))
                        for (j = start; j < i; j++) if (u[j] != '\r') u[j] = ' ';
                    start = i + 1;
                }
            }
            FC_TRY(&t) {
                FcProcessed* processed;
                FcList* program;
                fcSymbolsForHost(&t, t.symbols);
                processed = fcPreprocess(&t, u, n, fcDirectoryName(&t, fcFullPath(&t, ".", path)));
                processed->name = fcStr(&t, name);
                program = fcParseMultiple(&t, &processed, 1);
                svTestsCollect(&t, program, b, &first);
                fcBufStr(b, "],\"problems\":[]}");
            } FC_CATCH(&t) {
                FcList* diags = fcDiagnosticsOf(&t, &t.err, NULL);
                FcBuf m = {0};
                int k;
                fcBufStr(&m, "");
                for (k = 0; k < diags->count; k++) {
                    const FcDiagnostic* d = (const FcDiagnostic*)diags->items[k];
                    fcBufFmt(&m, "%s%s%s", k ? "\n" : "", d->message, d->line > 0 ? fcFmt(&t, " (line %d)", d->line) : "");
                }
                if (diags->count == 0) fcBufStr(&m, t.err.message ? t.err.message : "?");
                /* (the tests found before the error are dropped: a file that does not parse has none) */
                b->len = 0;
                fcBufStr(b, "{\"tests\":[],\"problems\":[");
                fcEsc(b, fcFmt(&t, "%s: %s", name, m.p));
                fcBufStr(b, "]}");
                fcBufFree(&m);
            } FC_END_TRY;
        } else fcBufStr(b, "],\"problems\":[]}");
    }
    fcU16Free(&src);
    fcCtxFree(&t);
}

/* ---- the declarations a markup file is bound against (docs/ROADMAP_FXML.md phase 7) ----
 * `local:Toolbar` and DataType="local:Person" name classes of the project: the markup of a project is bound against the sources of the project and of its
 * libraries - code and markup, the text of the open documents - as the workspace does it while it builds (workspace.c pjReadSourcesIn). A document that is part of no
 * project (no `project` message, no `key`) is bound alone. `own`: the text the request brings for `ownPath` instead of the one the server holds. */
#ifdef SV_HAVE_MARKUP
static FcList* svMarkupSources(FcCtx* t, SvServer* S, const SvProject* p, const SvSnapshot* snap, const char* ownPath, const uint16_t* own, int ownLen) {
    FcList* list;
    int i, k;
    if (!p) return NULL;
    list = fcListNew(t);
    for (i = -1; i < p->nlibs; i++) {
        const SvPFile* files = i < 0 ? p->files : p->libs[i].files;
        int n = i < 0 ? p->nfiles : p->libs[i].nfiles;
        for (k = 0; k < n; k++) {
            FmdSource* src;
            const SvText* x;
            if (!pjDeclarationFile(files[k].path)) continue;
            x = svOverlayIn(S, snap, &files[k]);
            if (!x) continue;
            src = (FmdSource*)fcAlloc(t, sizeof *src);
            src->path = fcStr(t, files[k].path);
            src->text = x->p;
            src->len = x->len;
            if (files[k].generated && x == files[k].text) {
                /* (the plan of `checkProject` holds the script made of a markup file: the binder reads the markup itself, as in a build - else a class
                 * the file declares has no root, and `<Style Target="local:Toolbar">` no property of it) */
                FcU16 raw = {0};
                uint16_t* copy;
                if (!fcReadText(files[k].path, &raw)) continue;
                copy = (uint16_t*)fcAlloc(t, sizeof(uint16_t) * (size_t)(raw.len + 1));
                if (raw.len) memcpy(copy, raw.p, sizeof(uint16_t) * (size_t)raw.len);
                src->text = copy;
                src->len = raw.len;
                fcU16Free(&raw);
            }
            if (own && ownPath && svSamePath(files[k].path, ownPath)) { src->text = own; src->len = ownLen; }
            fcListAdd(t, list, src);
        }
    }
    if (p->npackages > 0) {   /* (the classes of the installed packages the project references: `<g:Gauge>`) */
        FcList* specs = fcListNew(t);
        for (i = 0; i < p->npackages; i++) fcListAdd(t, specs, p->packages[i]);
        pjPackageSources(t, list, specs, pjStoreRoot);
    }
    return list;
}
/* The files of the project (and of its libraries) the design view may include to run its classes: code that only declares - no statement outside of a class - and markup
 * (docs/spec/SANDBOX.md, phase 9). `ownPath`, the document itself, is not there: the preview class stands for it. */
static FcList* svPreviewIncludes(FcCtx* t, SvServer* S, const SvProject* p, const char* ownPath) {
    FcList* list = fcListNew(t);
    int i, k;
    if (!p) return list;
    for (i = -1; i < p->nlibs; i++) {
        const SvPFile* files = i < 0 ? p->files : p->libs[i].files;
        int n = i < 0 ? p->nfiles : p->libs[i].nfiles;
        for (k = 0; k < n; k++) {
            const SvText* x;
            if (!pjDeclarationFile(files[k].path) || (ownPath && svSamePath(files[k].path, ownPath))) continue;
            x = svOverlayIn(S, NULL, &files[k]);
            if (!x) continue;
            if (fmIsUiMarkup(files[k].path)) { fcListAdd(t, list, (void*)fcStr(t, files[k].path)); continue; }
            {
                FdxFile* f = fdxScanFile(NULL, files[k].path, x->p, x->len, NULL);
                if (!f->lexFailed && !f->topLevelCode) fcListAdd(t, list, (void*)fcStr(t, files[k].path));
                fdxFileFree(f);
            }
        }
    }
    return list;
}
/* the project of a request about a document: the open document's, else `key` (a project sent with `project`), else the first project that has the file among its
 * files or those of its libraries (the designer of spark asks about a markup file without opening it) */
static const SvProject* svMarkupProjectOf(SvServer* S, const char* path, FcJson* params) {
    SvDoc* d = path ? svFindDoc(S, path) : NULL;
    const char* key = d && d->project ? d->project : params ? svJStr(params, "key") : NULL;
    SvProject* p = svFindProject(S, key);
    int i, k, j;
    if (p || key || !path) return p;
    for (i = 0; i < S->nprojects; i++) {
        for (k = 0; k < S->projects[i]->nfiles; k++) if (strcmp(S->projects[i]->files[k].path, path) == 0) return S->projects[i];
    }
    for (i = 0; i < S->nprojects; i++) {
        for (k = 0; k < S->projects[i]->nlibs; k++)
            for (j = 0; j < S->projects[i]->libs[k].nfiles; j++) if (strcmp(S->projects[i]->libs[k].files[j].path, path) == 0) return S->projects[i];
    }
    return NULL;
}
/* what runs with a context of markup sources: the binder keeps it in a variable of the process (and the schema it makes in a cache), so one at a time - the lock of the
 * generators, which the check thread holds while it generates the markup of a project */
static FcList* svMarkupEnter(FcList* sources) {
    gxInit();
    gxLock();
    return fmbSetContext(sources);
}
static void svMarkupLeave(FcList* old) {
    fmbSetContext(old);
    gxUnlock();
}
#endif
static void svGenerateIn(FcCtx* t, FcList* sources, const char* path, const uint8_t* bytes, size_t n, GxResult* r) {
#ifdef SV_HAVE_MARKUP
    if (sources && fmIsUiMarkup(path)) {
        FcList* old = svMarkupEnter(sources);
        FC_TRY(t) {
            gxGenerateAny(t, path, bytes, n, r);
        } FC_CATCH(t) {
            svMarkupLeave(old);
            fcRethrow(t);
        } FC_END_TRY;
        svMarkupLeave(old);
        return;
    }
#else
    (void)sources;
#endif
    gxGenerateAny(t, path, bytes, n, r);
}

static char** svInactiveDefines;   /* (main thread) the symbols of the project of the document asked about: they count when the request names no `defines` */
static int svInactiveDefineCount;
/* one message; false: exit */

/* ---- the generators' sources among the files of a project (docs/spec/FORGE_SERVE.md "Dokumente und Kontext") ----
 * A project names its sources as `forge plan --json` does: fire files and the files a generator makes fire of (`.fxml`, `.biscuit`, `.fdata`, those of the
 * generators of packages). The build compiles the script of such a file (workspace.c pjTryReadSource), so the analysis does: before a job runs, the text of
 * every such file among `others` and the libraries' files is replaced by its script - made by the same generator, the markup bound against the sources of
 * the job (the open documents count, as for `markupModel`). Remembered per path under the text it was made of (a markup file: and of the declarations it is
 * bound against, declindex.c fdxDeclarations - an edit in a body makes no script again); a file its generator fails on (half typed) keeps the last script that could be made, else it is left out (blank) - the document is still
 * analysed with the other files, not alone. Runs on the thread of the job, without the server's lock. */
typedef struct SvGen { struct SvGen* next; char* path; uint64_t key; bool ok; SvText* script; /* the last one that could be made; NULL: none yet */ } SvGen;
static SvGen* svGenFind(SvServer* S, const char* path) {
    SvGen* g;
    for (g = S->gens; g; g = g->next) if (strcmp(g->path, path) == 0) return g;
    return NULL;
}
/* (main thread) the script of a generator's source as it was made last, with a reference of its own (svTextUnref under the lock); NULL: not made yet */
static SvText* svGenLast(SvServer* S, const char* path) {
    SvGen* g;
    SvText* t;
    svLock(&S->mu);
    g = svGenFind(S, path);
    t = g ? svTextRef(g->script) : NULL;
    svUnlock(&S->mu);
    return t;
}
#ifdef SV_HAVE_MARKUP
static int svCmpSourcePath(const void* a, const void* b) { return strcmp((*(const FmdSource* const*)a)->path, (*(const FmdSource* const*)b)->path); }
#endif
#ifdef SV_HAVE_MARKUP
static uint64_t svDeclarationsOf(SvServer* S, const char* path, SvText* x) {
    uint64_t r;
    svLock(&S->mu);
    r = x->declarations;
    svUnlock(&S->mu);
    if (r) return r;
    gxInit();
    gxLock();
    r = fdxDeclarations(fdxScanFile(fdxGlobalCache(), path, x->p, x->len, NULL));   /* (the scan fmdAddText takes when a script has to be made) */
    gxUnlock();
    if (!r) r = 1;
    svLock(&S->mu);
    x->declarations = r;
    svUnlock(&S->mu);
    return r;
}
#endif
static void svJobGenerate(SvServer* S, SvJob* j) {
    static const uint16_t none[1] = { 0 };
    FcCtx t;
    FcList* sources = NULL;
    uint64_t context = 1469598103934665603ULL;
    int n = j->nothers + j->nlibTexts, i;
    bool any = false;
    if (j->generated) return;
    j->generated = true;
    for (i = 0; i < n && !any; i++) {
        const char* path = i < j->nothers ? j->otherPaths[i] : j->libPaths[i - j->nothers];
        bool script = i < j->nothers ? j->otherScript[i] : j->libScript[i - j->nothers];
        any = !script && pjIsMarkupFile(path);
    }
    if (!any) return;
    fcCtxInit(&t);
#ifdef SV_HAVE_MARKUP
    /* (what the markup is bound against: the declarations of the job's files - svMarkupSources for a job) */
    sources = fcListNew(&t);
    for (i = -1; i < n; i++) {
        const char* path = i < 0 ? j->path : i < j->nothers ? j->otherPaths[i] : j->libPaths[i - j->nothers];
        SvText* x = i < 0 ? j->text : i < j->nothers ? j->others[i] : j->libTexts[i - j->nothers];
        FmdSource* src;
        if (!path || !path[0] || !pjDeclarationFile(path)) continue;
        src = (FmdSource*)fcAlloc(&t, sizeof *src);
        src->path = fcStr(&t, path);
        src->text = x->p;
        src->len = x->len;
        fcListAdd(&t, sources, src);
        context += (svDeclarationsOf(S, path, x) ^ svHash((const uint16_t*)path, (int)(strlen(path) / 2))) * 0x9E3779B97F4A7C15ULL;   /* (whatever the order: the document of one job is another file of the next) */
    }
    /* (by path: the schema of the project is remembered under its sources in their order - markupderive.c fmdProjectState -, and the document of one job is
     * another file of the next) */
    if (sources->count > 1) qsort(sources->items, (size_t)sources->count, sizeof(void*), svCmpSourcePath);
    if (j->npackages > 0) {
        FcList* specs = fcListNew(&t);
        for (i = 0; i < j->npackages; i++) { fcListAdd(&t, specs, j->packages[i]); context += svHash((const uint16_t*)j->packages[i], (int)(strlen(j->packages[i]) / 2)); }
        FC_TRY(&t) {
            pjPackageSources(&t, sources, specs, pjStoreRoot);
        } FC_CATCH(&t) {
        } FC_END_TRY;
    }
#endif
    for (i = 0; i < n; i++) {
        const char* path = i < j->nothers ? j->otherPaths[i] : j->libPaths[i - j->nothers];
        SvText** slot = i < j->nothers ? &j->others[i] : &j->libTexts[i - j->nothers];
        bool script = i < j->nothers ? j->otherScript[i] : j->libScript[i - j->nothers];
        uint64_t key;
        SvGen* g;
        SvText* made = NULL;
        bool known = false, ok = false;
        if (script || !pjIsMarkupFile(path)) continue;
        key = (*slot)->hash ^ ((uint64_t)S->epoch * 0x9E3779B97F4A7C15ULL);
        if (fmIsUiMarkup(path)) key = (key * 1099511628211ULL) ^ context;
        svLock(&S->mu);
        g = svGenFind(S, path);
        if (g && g->key == key) { known = true; made = svTextRef(g->script); }
        svUnlock(&S->mu);
        if (!known) {
            FcCtx gc;
            int64_t started = svNowMs();
            fcCtxInit(&gc);
            FC_TRY(&gc) {
                GxResult r;
                FcBuf b = {0};
                fcBufStr(&b, "");
                fcOut8(&b, fc8FromU16(&gc, (*slot)->p, (*slot)->len));
                svGenerateIn(&gc, sources, path, (const uint8_t*)b.p, b.len, &r);
                fcBufFree(&b);
                if (r.ok && r.data && !r.resource) {
                    FcU16 u = {0};
                    fcDecodeText(r.data, r.n, &u);
                    made = svTextNew(u.p, u.len);
                    fcU16Free(&u);
                    ok = true;
                }
            } FC_CATCH(&gc) {
            } FC_END_TRY;
            fcCtxFree(&gc);
            svLock(&S->mu);
            g = svGenFind(S, path);
            if (!g) {
                g = (SvGen*)calloc(1, sizeof *g);
                g->path = svDup(path);
                g->next = S->gens;
                S->gens = g;
            }
            g->key = key;
            g->ok = ok;
            if (ok) { svTextUnref(g->script); g->script = svTextRef(made); }
            else made = svTextRef(g->script);   /* (the last one that could be made) */
            svUnlock(&S->mu);
            svLog(S, "generated %s: %s, %d ms", path, ok ? "ok" : made ? "failed (the last script is kept)" : "failed", (int)(svNowMs() - started));
        }
        if (!made) made = svTextNew(none, 0);
        svLock(&S->mu);
        svTextUnref(*slot);
        *slot = made;
        svUnlock(&S->mu);
    }
    /* (the libraries of the job point into their texts) */
    {
        int at = 0, k, q;
        for (k = 0; k < j->nlibs; k++)
            for (q = 0; q < j->libs[k].nfiles; q++, at++) { j->libs[k].files[q].text = j->libTexts[at]->p; j->libs[k].files[q].len = j->libTexts[at]->len; }
    }
    fcCtxFree(&t);
}
/* the bytes of a file as the server has it: the text of the open document (UTF-8), else the file; NULL: neither */
static uint8_t* svBytesOf(SvServer* S, const char* path, const char* text, size_t* n) {
    SvDoc* d;
    FcBuf b = {0};
    uint8_t* r;
    FcCtx t;
    if (!text) {
        svLock(&S->mu);
        d = svFindDoc(S, path);
        if (d) {
            fcCtxInit(&t);
            fcBufStr(&b, "");
            fcOut8(&b, fc8FromU16(&t, d->text->p, d->text->len));
            fcCtxFree(&t);
        }
        svUnlock(&S->mu);
        if (!d) return fbReadFile(path, n);
    } else { fcBufStr(&b, ""); fcOut8(&b, text); }
    r = (uint8_t*)malloc(b.len + 1);
    if (!r) fbOutOfMemory();
    memcpy(r, b.p, b.len);
    *n = b.len;
    fcBufFree(&b);
    return r;
}
/* `generate` (docs/spec/GENERATORS.md): what the generator of a file makes of it - the open document's text, `text`, or the file - as `forge generate --json` */
/* `format` (docs/tools/formatter.md): params `path`, `text?` (else the open document, else the file), `from?`, `to?` (offsets: the lines of the selection; none:
 * the whole text). Result: {"path","version"?,"formatted":true,"changed":bool,"edits":[{"offset","removed","text"}]}, or "formatted":false with "reason" and "line"
 * for a text with a syntax error (the edits are empty). */
static void svFormatText(FcBuf* b, const uint16_t* s, int n) {
    int i;
    fcBufChar(b, '"');
    for (i = 0; i < n; i++) if (s[i] == '\n') fcBufStr(b, "\\n"); else if (s[i] == '\r') fcBufStr(b, "\\r"); else if (s[i] == '\t') fcBufStr(b, "\\t"); else if (s[i] == ' ') fcBufChar(b, ' ');
    fcBufChar(b, '"');
}
static void svFormatResult(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc) {
    const char* path = svJStr(params, "path");
    const char* text = svJStr(params, "text");
    size_t bytes = 0;
    uint8_t* raw;
    double num;
    int from = 0, to;
    SvDoc* d;
    FcU16 u = {0};
    FcCtx t;
    FtResult r;
    if (!path || !(ftIsFire(path) || ftIsMarkup(path))) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
    raw = svBytesOf(S, path, text, &bytes);
    if (!raw) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "document");
    fcDecodeText(raw, bytes, &u);
    free(raw);
    to = u.len;
    if (svJNum(params, "from", &num)) from = num < 0 ? 0 : num > u.len ? u.len : (int)num;
    if (svJNum(params, "to", &num)) to = num < 0 ? 0 : num > u.len ? u.len : (int)num;
    if (to < from) { int x = to; to = from; from = x; }
    if (to > from && to < u.len && u.p[to - 1] == '\n') to--;   /* (a selection that ends at the start of a line does not take that line) */
    while (from > 0 && u.p[from - 1] != '\n') from--;
    while (to < u.len && u.p[to] != '\n') to++;
    fcCtxInit(&t);
    r = ftFormat(&t, u.p, u.len, ftIsMarkup(path));
    fcBufStr(b, "{\"path\":");
    svJsonEsc(b, path);
    d = text ? NULL : svFindDoc(S, path);
    if (d) fcBufFmt(b, ",\"version\":%d", d->version);
    fcBufFmt(b, ",\"formatted\":%s", r.ok ? "true" : "false");
    if (!r.ok) {
        fcBufStr(b, ",\"reason\":");
        svJsonEsc(b, r.why);
        fcBufFmt(b, ",\"line\":%d", r.line);
    }
    fcBufFmt(b, ",\"changed\":%s,\"edits\":[", r.changed ? "true" : "false");
    if (r.changed) ftEdits(b, u.p, u.len, &r, from, to, svFormatText);
    fcBufStr(b, "]}");
    fcU16Free(&u);
    fcCtxFree(&t);
}

/* the warnings of a generator without those the project switches off (settings.noWarn) */
static void svGenMute(FcCtx* c, GxResult* r, const char* path, const SvProject* p) {
    FcList* codes = p ? svCodeList(c, p->noWarn, p->nnoWarn, NULL) : NULL;
    FcList* kept;
    int i, k;
    if (p) for (i = 0; i < p->nlibs; i++)   /* (a file of a library: the library's own setting) */
        for (k = 0; k < p->libs[i].nfiles; k++) if (svSamePath(p->libs[i].files[k].path, path)) codes = svCodeList(c, p->libs[i].noWarn, p->libs[i].nnoWarn, NULL);
    if (!codes || !r->diags) return;
    kept = fcListNew(c);
    for (i = 0; i < r->diags->count; i++) {
        GxDiag* d = (GxDiag*)r->diags->items[i];
        if (!(streq0(d->severity, "warning") && fcNoWarnHas(codes, d->code ? d->code : "GEN"))) fcListAdd(c, kept, d);
    }
    r->diags = kept;
}
static void svGenerateResult(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc) {
    FcCtx t;
    const char* path = params ? svJStr(params, "path") : NULL;
    uint8_t* bytes;
    size_t n = 0;
    GxResult r;
    if (!path) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
    fcCtxInit(&t);
    bytes = svBytesOf(S, path, svJStr(params, "text"), &n);
    if (!bytes) { fcCtxFree(&t); fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "document"); }
    gxKnowProjectOf(path, svJStr(params, "project"));
    {
        FcList* sources = NULL;
#ifdef SV_HAVE_MARKUP
        const char* text = svJStr(params, "text");
        FcU16 ownText = {0};
        if (text) fcU16FromFc8(text, &ownText);
        sources = svMarkupSources(&t, S, svMarkupProjectOf(S, path, params), NULL, path, ownText.p, ownText.len);
#endif
        svGenerateIn(&t, sources, path, bytes, n, &r);
#ifdef SV_HAVE_MARKUP
        svGenMute(&t, &r, path, svMarkupProjectOf(S, path, params));
        fcU16Free(&ownText);
#endif
    }
    free(bytes);
    fcBufStr(b, "");
    gxResultJson(&t, b, path, &r, !r.resource);
    fcCtxFree(&t);
}
/* the diagnostics of a generator as `items` */
static void svGenItems(FcBuf* b, const char* path, const GxResult* r) {
    int i;
    fcBufChar(b, '[');
    for (i = 0; i < r->diags->count; i++) {
        const GxDiag* d = (const GxDiag*)r->diags->items[i];
        if (i) fcBufChar(b, ',');
        fcBufFmt(b, "{\"line\":%d,\"column\":%d,\"severity\":\"%s\",\"code\":\"%s\",\"message\":", d->line, d->column, d->severity, d->code ? d->code : "GEN");
        svJsonEsc(b, d->message);
        fcBufStr(b, ",\"file\":");
        svJsonEsc(b, path);
        fcBufChar(b, '}');
    }
    fcBufChar(b, ']');
}
/* `checkProject` (F0): the diagnostics of every file of a project in one request - what spark did with `diagnose` per file (svAnalyzeProjectFiles).
 * params: `project` (a .fireproj or .firesln: the server makes the plan, as `build` - with `name` a project of a solution, else its start project) or `key`
 * (a project sent with `project`); the open documents are overlays. A file a generator makes source of is checked by its generator (its diagnostics, with
 * their file); every other file is analysed in the context of the project, as `diagnose` would. Result:
 * {"project","ms","errors":[...the problems of the plan],"files":[{"path","version"?,"items":[...]}]}
 *
 * It runs on the check thread (docs/spec/FORGE_SERVE.md "Transport"), one check at a time: the main thread checks the params, copies the client's project
 * (`key`) and the open documents as they are at the request (SvSnapshot) and queues it - an edit before the request counts, one after it does not, and the
 * requests about documents are answered while the check runs. Between two files (the safe point) a `cancel` ends it with `cancelled`. */
typedef struct SvCheck {
    struct SvCheck* next;
    int64_t id;
    char* key; char* file; char* name;
    SvProject* project;      /* `key`: a copy of the client's project at the request */
    SvSnapshot snap;
    bool cancelled;
} SvCheck;
static int svCheckCount;

/* (under the lock) */
static SvProject* svProjectCopy(const SvProject* p) {
    SvProject* r = (SvProject*)calloc(1, sizeof *r);
    int i, k;
    r->key = svDup(p->key); r->strict = p->strict; r->ownImport = svDup(p->ownImport); r->projectFile = svDup(p->projectFile); r->stamp = p->stamp;
    r->packages = (char**)calloc((size_t)p->npackages + 1, sizeof(char*));
    for (i = 0; i < p->npackages; i++) r->packages[i] = svDup(p->packages[i]);
    r->npackages = p->npackages;
    r->defines = (char**)calloc((size_t)p->ndefines + 1, sizeof(char*));
    for (i = 0; i < p->ndefines; i++) r->defines[i] = svDup(p->defines[i]);
    r->ndefines = p->ndefines;
    r->noWarn = svDupStrs(p->noWarn, p->nnoWarn); r->nnoWarn = p->nnoWarn;
    r->widths = p->widths;
    r->files = (SvPFile*)calloc((size_t)p->nfiles + 1, sizeof(SvPFile));
    for (i = 0; i < p->nfiles; i++) { r->files[i].path = svDup(p->files[i].path); r->files[i].text = svTextRef(p->files[i].text); r->files[i].generated = p->files[i].generated; r->files[i].fromDisk = p->files[i].fromDisk; r->files[i].stamp = p->files[i].stamp; }
    r->nfiles = p->nfiles;
    r->libs = (SvPLib*)calloc((size_t)p->nlibs + 1, sizeof(SvPLib));
    for (i = 0; i < p->nlibs; i++) {
        const SvPLib* l = &p->libs[i];
        SvPLib* m = &r->libs[i];
        m->import = svDup(l->import); m->name = svDup(l->name); m->ns = svDup(l->ns); m->projectFile = svDup(l->projectFile);
        m->noWarn = svDupStrs(l->noWarn, l->nnoWarn); m->nnoWarn = l->nnoWarn;
        m->names = (char**)calloc((size_t)l->nnames + 1, sizeof(char*));
        for (k = 0; k < l->nnames; k++) m->names[k] = svDup(l->names[k]);
        m->nnames = l->nnames;
        m->requires = (char**)calloc((size_t)l->nrequires + 1, sizeof(char*));
        for (k = 0; k < l->nrequires; k++) m->requires[k] = svDup(l->requires[k]);
        m->nrequires = l->nrequires;
        m->files = (SvPFile*)calloc((size_t)l->nfiles + 1, sizeof(SvPFile));
        for (k = 0; k < l->nfiles; k++) { m->files[k].path = svDup(l->files[k].path); m->files[k].text = svTextRef(l->files[k].text); m->files[k].generated = l->files[k].generated; m->files[k].fromDisk = l->files[k].fromDisk; m->files[k].stamp = l->files[k].stamp; }
        m->nfiles = l->nfiles;
    }
    r->nlibs = p->nlibs;
    return r;
}
/* the open documents now (under the lock) */
static void svSnapTake(SvServer* S, SvSnapshot* s) {
    int i;
    s->docs = (SvSnapDoc*)calloc((size_t)S->ndocs + 1, sizeof(SvSnapDoc));
    s->ndocs = S->ndocs;
    for (i = 0; i < S->ndocs; i++) {
        s->docs[i].path = svDup(S->docs[i]->path);
        s->docs[i].text = svTextRef(S->docs[i]->text);
        s->docs[i].version = S->docs[i]->version;
        s->docs[i].base = svDup(S->docs[i]->base);
    }
}
/* (under the lock) */
static void svSnapFree(SvSnapshot* s) {
    int i;
    for (i = 0; i < s->ndocs; i++) { free(s->docs[i].path); svTextUnref(s->docs[i].text); free(s->docs[i].base); }
    free(s->docs);
    s->docs = NULL; s->ndocs = 0;
}
/* (under the lock) */
static void svCheckFree(SvCheck* k) {
    svSnapFree(&k->snap);
    if (k->project) svProjectFree(k->project);
    free(k->key); free(k->file); free(k->name);
    free(k);
}
/* the bytes of a file for its generator: the document's text at the request (UTF-8), else the file */
static uint8_t* svSnapBytes(SvServer* S, const SvSnapshot* snap, const char* path, size_t* n) {
    const SvSnapDoc* sd;
    FcBuf b = {0};
    uint8_t* r;
    FcCtx t;
    (void)S;
    sd = svSnapFind(snap, path);
    if (!sd) return fbReadFile(path, n);
    fcCtxInit(&t);
    fcBufStr(&b, "");
    fcOut8(&b, fc8FromU16(&t, sd->text->p, sd->text->len));
    fcCtxFree(&t);
    r = (uint8_t*)malloc(b.len + 1);
    if (!r) fbOutOfMemory();
    memcpy(r, b.p, b.len);
    *n = b.len;
    fcBufFree(&b);
    return r;
}
static bool svCheckCancelled(SvServer* S, SvCheck* k) {
    bool r;
    svLock(&S->mu);
    r = k->cancelled;
    svUnlock(&S->mu);
    return r;
}

/* The files of the check that are no markup in one analysis (svAnalyzeProjectFiles): their diagnostics by the index of `paths` (in `byPath`, allocated in
 * `c`; a warning of a library goes with the first of them, once). false: they are checked file by file (a file is not part of the project's sources, or
 * the files do not make one program - a file that does not parse), or the check was cancelled at a safe point between the steps of the analysis (the
 * loop of the caller then ends it with `cancelled` at once). */
typedef struct SvCheckStop { SvServer* S; SvCheck* chk; } SvCheckStop;
static bool svCheckStop(void* arg) { SvCheckStop* x = (SvCheckStop*)arg; return svCheckCancelled(x->S, x->chk); }
static bool svCheckAll(SvServer* S, SvCheck* chk, SvProject* p, FcList* paths, FcCtx* c, FcList*** byPath) {
    static const uint16_t none[1] = { 0 };
    SvCheckStop stop;
    SvDoc d;
    SvJob* j;
    SvAnalysisIn in;
    SvFile* files;
    FcList* diags;
    FcList** lists;
    FcCtx* saved;
    int* owners = NULL;
    int i, k, first = -1;
    for (i = 0; i < paths->count; i++) {
        const char* path = (const char*)paths->items[i];
        bool known = false;
        if (pjIsMarkupFile(path)) continue;
        for (k = 0; k < p->nfiles && !known; k++) known = svSamePath(p->files[k].path, path);
        if (!known) return false;
        if (first < 0) first = i;
    }
    if (first < 0) return false;
    memset(&d, 0, sizeof d);
    d.path = (char*)"";   /* (no file of the project: every file is one of the job's `others`) */
    d.text = svTextNew(none, 0);
    d.base = svDup(fcDirectoryName(c, p->projectFile ? p->projectFile : (const char*)paths->items[first]));
    svLock(&S->mu);
    j = svTakeJobIn(S, &d, p, &chk->snap);
    svUnlock(&S->mu);
    svJobGenerate(S, j);
    files = (SvFile*)fcAlloc(j->c, sizeof(SvFile) * (size_t)(j->nothers + 1));
    for (i = 0; i < j->nothers; i++) { files[i].path = fcStr(j->c, j->otherPaths[i]); files[i].text = j->others[i]->p; files[i].len = j->others[i]->len; }
    memset(&in, 0, sizeof in);
    in.text = j->text->p;
    in.len = 0;
    in.base = j->base;
    in.path = j->path;
    in.noWarn = j->noWarn;
    in.defines = j->defines;
    in.ndefines = j->ndefines;
    in.others = files;
    in.nothers = j->nothers;
    in.libs = j->libs;
    in.nlibs = j->nlibs;
    in.hasPlan = j->libs != NULL;
    in.strict = j->strict;
    in.ownImport = j->ownImport;
    in.projectFile = j->projectFile;
    in.widths = j->widths;
    saved = S->clang.tmp;
    S->clang.tmp = svNewCtx();
    stop.S = S; stop.chk = chk;
    diags = svAnalyzeProjectFiles(j->c, &S->clang, S->preludePath, S->storeRoot, &in, &owners, svCheckStop, &stop);
    svFreeCtx(S->clang.tmp);
    S->clang.tmp = saved;
    lists = NULL;
    if (diags) {
        lists = (FcList**)fcAlloc(c, sizeof(FcList*) * (size_t)(paths->count + 1));
        for (i = 0; i < paths->count; i++) lists[i] = fcListNew(c);
        for (i = 0; i < diags->count; i++) {
            const FcDiagnostic* x = (const FcDiagnostic*)diags->items[i];
            int at = first;
            if (owners[i] >= 0)
                for (k = 0; k < paths->count; k++) if (svSamePath((const char*)paths->items[k], j->otherPaths[owners[i]])) { at = k; break; }
            if (owners[i] >= 0 && at == first && !svSamePath((const char*)paths->items[first], j->otherPaths[owners[i]])) continue;   /* (a source the check does not list: a generated one) */
            fcListAdd(c, lists[at], svCopyDiag(c, x));
        }
        for (i = 0; i < paths->count; i++) svSortDiags(lists[i]);
    }
    svLock(&S->mu);
    svFreeJob(j);
    svTextUnref(d.text);
    svUnlock(&S->mu);
    free(d.base);
    *byPath = lists;
    return lists != NULL;
}

/* the check itself (on the check thread); false: cancelled (nothing written) */
static bool svCheckProject(SvServer* S, SvCheck* chk, FcBuf* b, FcCtx* mc) {
    FcCtx pc;
    FcCtx* c = &pc;
    const char* volatile projectName = chk->key;
    SvProject* volatile temp = NULL;
    SvProject* p;
    FcList* volatile paths = NULL;
    FcList* volatile errors = NULL;
    FcList* markupSources = NULL;
    const char* volatile problem = NULL;
    int64_t started = svNowMs();
    int i, k;
    FcList* volatile failed = NULL;  /* (the sources their generator failed on) */
    bool done = true;
    FcList** whole = NULL;   /* the diagnostics of each file of `paths` from one analysis of all of them (svCheckAll); NULL: file by file */
    fcCtxInit(c);
    paths = fcListNew(c);
    errors = fcListNew(c);
    if (chk->project) {
        for (i = 0; i < chk->project->nfiles; i++) fcListAdd(c, paths, (void*)fcStr(c, chk->project->files[i].path));
    } else {
        const char* file = chk->file;
        const char* name = chk->name;
        /* (the project model keeps a little state of the process while it sorts - pjExpandCtx: under the lock of the generators, whose programs the analysis
         * thread may be compiling from projects of their own) */
        gxInit();
        gxLock();
        FC_TRY(c) {
            PjWorkspace* w = pjWorkspaceOpen(c, file);
            PjLoaded* l = pjSelectProject(w, name);
            PjPlan* plan = pjPlanCreate(w, l, true);
            PjPlan* named;
            SvProject* np = (SvProject*)calloc(1, sizeof *np);
            projectName = l->project->name;
            /* (the sources as the project names them, without generating: a source its generator fails on is not in the plan - it is listed with the
             * diagnostics of its generator below, not as a problem of the plan) */
            pjPlanNoGenerate = true;
            named = pjPlanCreate(w, l, true);
            pjPlanNoGenerate = false;
            failed = fcListNew(c);
            for (i = 0; i < named->sources->count; i++) {
                const PjSource* s = (const PjSource*)named->sources->items[i];
                bool there = false;
                for (k = 0; k < plan->sources->count && !there; k++) there = svSamePath(((const PjSource*)plan->sources->items[k])->path, s->path);
                if (!there && pjIsMarkupFile(s->path)) fcListAdd(c, failed, (void*)s->path);
            }
            for (i = 0; i < plan->errors->count; i++) {
                const char* e = (const char*)plan->errors->items[i];
                bool ofFailed = false;
                for (k = 0; k < failed->count && !ofFailed; k++) {
                    const char* fname = pjFileName((const char*)failed->items[k]);
                    ofFailed = strncmp(e, fname, strlen(fname)) == 0 && e[strlen(fname)] == ':';
                }
                if (!ofFailed) fcListAdd(c, errors, (void*)e);
            }
            np->key = svDup(fcFmt(c, "check:%d:%s", ++svCheckCount, l->project->filePath));
            np->strict = plan->settings->typeChecking && svEqIC(plan->settings->typeChecking, "strict");
            np->ownImport = l->project->type == PJ_LIBRARY ? svDup(pjImportName(c, l->project)) : NULL;
            np->projectFile = svDup(l->project->filePath);
            /* (the symbols of a build of it: linkplan.c) */
            np->defines = (char**)calloc((size_t)(plan->settings->defines ? plan->settings->defines->count : 0) + 2, sizeof(char*));
            for (i = 0; plan->settings->defines && i < plan->settings->defines->count; i++) np->defines[np->ndefines++] = svDup((const char*)plan->settings->defines->items[i]);
            if (plan->settings->windowClass && svEqIC(plan->settings->windowClass, "instance")) np->defines[np->ndefines++] = svDup("windowclass_instance");
            np->noWarn = svDupList(plan->settings->noWarn, &np->nnoWarn);
            np->widths = svWidthsOf(plan->settings->intWidth, plan->settings->floatWidth, plan->settings->arrayWidth, plan->settings->engine, plan->settings->target, np->projectFile);
            np->files = (SvPFile*)calloc((size_t)plan->sources->count + 1, sizeof(SvPFile));
            for (i = 0; i < plan->sources->count; i++) {
                const PjSource* s = (const PjSource*)plan->sources->items[i];
                np->files[np->nfiles].path = svDup(s->path);
                np->files[np->nfiles].text = svTextFromFc8(s->text);
                np->files[np->nfiles].generated = pjIsMarkupFile(s->path);   /* (the plan made the script) */
                np->nfiles++;
            }
            for (i = 0; i < named->sources->count; i++) {   /* (in the order of the project, the failed ones among them) */
                const char* path = ((const PjSource*)named->sources->items[i])->path;
                bool keep = fcListHasStr(failed, path);
                for (k = 0; k < plan->sources->count && !keep; k++) keep = svSamePath(((const PjSource*)plan->sources->items[k])->path, path);
                if (keep) fcListAdd(c, paths, (void*)path);
            }
            np->libs = (SvPLib*)calloc((size_t)plan->libraries->count + 1, sizeof(SvPLib));
            for (i = 0; i < plan->libraries->count; i++) {
                const PjLibrary* lib = (const PjLibrary*)plan->libraries->items[i];
                SvPLib* pl = &np->libs[np->nlibs++];
                const char* ns = pjLibraryNamespace(lib);
                pl->import = svDup(lib->importName);
                pl->name = svDup(lib->project->project->name);
                pl->ns = svDup(ns);
                pl->projectFile = svDup(lib->project->project->filePath);
                pl->noWarn = svDupList(lib->settings ? lib->settings->noWarn : NULL, &pl->nnoWarn);
                pl->names = (char**)calloc(2, sizeof(char*));
                pl->names[0] = svDup(lib->importName);
                pl->nnames = 1;
                pl->requires = (char**)calloc((size_t)lib->requires->count + 1, sizeof(char*));
                for (k = 0; k < lib->requires->count; k++) pl->requires[pl->nrequires++] = svDup((const char*)lib->requires->items[k]);
                pl->files = (SvPFile*)calloc((size_t)lib->sources->count + 1, sizeof(SvPFile));
                for (k = 0; k < lib->sources->count; k++) {
                    const PjSource* s = (const PjSource*)lib->sources->items[k];
                    pl->files[pl->nfiles].path = svDup(s->path);
                    pl->files[pl->nfiles].text = svTextFromFc8(s->text);
                    pl->files[pl->nfiles].generated = pjIsMarkupFile(s->path);
                    pl->nfiles++;
                }
            }
            temp = np;
        } FC_CATCH(c) {
            pjPlanNoGenerate = false;
            if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) {
                const char* why = fcStr(mc, c->err.message ? c->err.message : "internal");
                gxUnlock();
                fcCtxFree(c);
                fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, why);
            }
            problem = c->err.message;
        } FC_END_TRY;
        gxUnlock();
        if (!temp) {
            fcBufStr(b, "{\"project\":null,\"ms\":0,\"errors\":[");
            svJsonEsc(b, problem ? problem : "?");
            fcBufStr(b, "],\"files\":[]}");
            fcCtxFree(c);
            return true;
        }
    }
    p = temp ? temp : chk->project;
    markupSources = NULL;
#ifdef SV_HAVE_MARKUP
    markupSources = svMarkupSources(c, S, p, &chk->snap, NULL, NULL, 0);   /* (the markup of the project is bound against its sources: `local:` classes, DataType) */
#endif
    fcBufStr(b, "{\"project\":");
    svJsonEsc(b, projectName);
    fcBufStr(b, ",\"errors\":[");
    for (i = 0; i < errors->count; i++) { if (i) fcBufChar(b, ','); svJsonEsc(b, (const char*)errors->items[i]); }
    /* (one analysis of all the files that are no markup; else each file with the others around it, as `diagnose` does) */
    if (!svCheckCancelled(S, chk) && !svCheckAll(S, chk, p, paths, c, &whole)) whole = NULL;
    fcBufStr(b, "],\"files\":[");
    for (i = 0; i < paths->count; i++) {
        const char* path = (const char*)paths->items[i];
        const SvSnapDoc* open = svSnapFind(&chk->snap, path);
        if (svCheckCancelled(S, chk)) { done = false; break; }   /* (the safe point: between two files) */
        if (i) fcBufChar(b, ',');
        fcBufStr(b, "{\"path\":");
        svJsonEsc(b, path);
        if (open) fcBufFmt(b, ",\"version\":%d", open->version);
        fcBufStr(b, ",\"items\":");
        if (pjIsMarkupFile(path)) {
            size_t n = 0;
            uint8_t* bytes = svSnapBytes(S, &chk->snap, path, &n);
            GxResult r;
            FcCtx t;
            fcCtxInit(&t);
            if (bytes) svGenerateIn(&t, markupSources, path, bytes, n, &r);
            else { memset(&r, 0, sizeof r); r.diags = fcListNew(&t); gxAddDiag(&t, &r, "error", 0, 0, "the file cannot be read"); }
            free(bytes);
            svGenMute(&t, &r, path, p);
            svGenItems(b, path, &r);
            fcCtxFree(&t);
        } else if (whole) {
            svDiagItems(b, whole[i]);
        } else {
            SvDoc d;
            SvJob* j;
            SvText* own = NULL;
            char* items;
            memset(&d, 0, sizeof d);
            d.path = (char*)path;
            for (k = 0; k < p->nfiles && !own; k++) if (svSamePath(p->files[k].path, path)) own = p->files[k].text;
            svLock(&S->mu);
            d.text = open ? svTextRef(open->text) : own ? svTextRef(own) : NULL;
            svUnlock(&S->mu);
            if (!d.text) d.text = svTextFromFile(path);
            d.version = open ? open->version : 0;
            d.base = open && open->base ? svDup(open->base) : svDup(fcDirectoryName(c, path));
            svLock(&S->mu);
            j = svTakeJobIn(S, &d, p, &chk->snap);
            svUnlock(&S->mu);
            items = svRunJob(S, &S->clang, j);
            fcBufStr(b, items);
            free(items);
            svLock(&S->mu);
            svFreeJob(j);
            svTextUnref(d.text);
            svUnlock(&S->mu);
            free(d.base);
        }
        fcBufChar(b, '}');
    }
    if (done && p->projectFile) {   /* (settings.noWarn names a code that no warning has: a warning of the project file) */
        FcList* bad = NULL;
        FcList* codes = svCodeList(c, p->noWarn, p->nnoWarn, NULL);
        for (i = 0; i < p->nnoWarn; i++)
            if (!fcIsWarningCode(fcWarningCodeOf(c, p->noWarn[i])) && !fcNoWarnHas(codes, "E2025")) {
                if (!bad) bad = fcListNew(c);
                fcListAdd(c, bad, pjNoWarnProblem(c, p->projectFile, p->noWarn[i]));
            }
        if (bad) {
            if (paths->count > 0) fcBufChar(b, ',');
            fcBufStr(b, "{\"path\":");
            svJsonEsc(b, p->projectFile);
            fcBufStr(b, ",\"items\":");
            svDiagItems(b, bad);
            fcBufChar(b, '}');
        }
    }
    fcBufFmt(b, "],\"ms\":%d}", (int)(svNowMs() - started));
    if (temp) {
        svLock(&S->mu);
        svProjectFree(temp);
        svUnlock(&S->mu);
    }
    fcCtxFree(c);
    return done;
}

/* the check thread: the queued `checkProject` requests, one after the other; each is answered exactly once (result, `cancelled` or an error) */
SV_THREAD_FN(svCheckThread) {
    SvServer* S = (SvServer*)arg;
    svLock(&S->mu);
    while (!S->stopping) {
        SvCheck* chk = S->cHead;
        FcCtx mc;
        FcBuf b = {0};
        volatile bool failed = false;
        volatile bool done = true;
        if (!chk) { svCondWait(&S->checkCond, &S->mu, -1); continue; }
        S->cHead = chk->next;
        if (!S->cHead) S->cTail = NULL;
        S->cRunning = chk;
        if (S->forgetC) { S->forgetC = false; svForgetImports(&S->clang); }
        svUnlock(&S->mu);
        fcCtxInit(&mc);
        S->clang.tmp = svNewCtx();
        fcBufStr(&b, "");
        if (svCheckCancelled(S, chk)) done = false;
        else {
            FC_TRY(&mc) {
                done = svCheckProject(S, chk, &b, &mc);
            } FC_CATCH(&mc) {
                failed = true;
            } FC_END_TRY;
        }
        if (failed) {
            svReplyError(S, chk->id, "internal", mc.err.message ? mc.err.message : "internal");
            svLog(S, "checkProject failed: %s", mc.err.message ? mc.err.message : "?");
        } else if (!done) svReplyError(S, chk->id, "cancelled", "cancelled");
        else svReply(S, chk->id, b.p);
        fcBufFree(&b);
        svFreeCtx(S->clang.tmp);
        S->clang.tmp = NULL;
        fcCtxFree(&mc);
        svGiveBack();
        svLock(&S->mu);
        S->cRunning = NULL;
        svCheckFree(chk);
        S->checksBusy--;
        svCondSignal(&S->checkDone);
    }
    svUnlock(&S->mu);
    SV_THREAD_RET;
}

/* `checkProject` on the main thread: the params, the copies, into the queue of the check thread */
static void svQueueCheck(SvServer* S, int64_t id, FcJson* params, FcCtx* mc) {
    const char* key = params ? svJStr(params, "key") : NULL;
    const char* file = params ? svJStr(params, "project") : NULL;
    SvCheck* chk;
    if (!key && !file) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
    chk = (SvCheck*)calloc(1, sizeof *chk);
    chk->id = id;
    chk->key = svDup(key);
    chk->file = key ? NULL : svDup(file);
    chk->name = svDup(params ? svJStr(params, "name") : NULL);
    svLock(&S->mu);
    if (key) {
        SvProject* p = svFindProject(S, key);
        if (!p) { svCheckFree(chk); svUnlock(&S->mu); fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "project"); }
        chk->project = svProjectCopy(p);
    }
    svSnapTake(S, &chk->snap);
    if (S->cTail) S->cTail->next = chk; else S->cHead = chk;
    S->cTail = chk;
    S->checksBusy++;
    svCondSignal(&S->checkCond);
    svUnlock(&S->mu);
}
/* `cancel` of a queued or running check, or of a `diagnose` that waits for the analysis thread (under the lock) */
static void svCancelCheck(SvServer* S, int64_t id) {
    SvCheck* k;
    SvAsk* a;
    if (id < 0) return;
    for (a = S->aHead; a; a = a->next) if (a->id == id) a->cancelled = true;
    for (k = S->cHead; k; k = k->next) if (k->id == id) k->cancelled = true;
    if (S->cRunning && S->cRunning->id == id) S->cRunning->cancelled = true;
}

static bool svHandle(SvServer* S, SvMsg* m, int* exitCode) {
    FcCtx mc;
    FcJsonReader jr;
    FcJson* msg;
    FcJson* params;
    const char* method;
    double num;
    volatile int64_t id = -1;
    volatile bool keep = true;
    volatile bool failed = false;
    fcCtxInit(&mc);
    jr.c = &mc; jr.p = m->line; jr.bad = false;
    msg = fcJsonValue(&jr);
    if (jr.bad || msg->kind != FJ_OBJ) {
        svLog(S, "bad line: %.200s", m->line);
        if (m->id >= 0) svReplyError(S, m->id, "parse", "not a JSON object");
        fcCtxFree(&mc);
        return true;
    }
    /* (an `id` is a whole number >= 0; any other is answered with `"id":null` and the request is not run) */
    if (fcJsonGet(msg, "id") && fcJsonGet(msg, "id")->kind != FJ_NULL) {
        if (!svJNum(msg, "id", &num) || !(num >= 0 && num <= 9007199254740991.0) || num != (double)(int64_t)num) {
            FcBuf b = {0};
            fcBufStr(&b, "{\"id\":null,\"error\":{\"code\":\"params\",\"message\":\"id\"}}");
            svSend(S, &b);
            fcBufFree(&b);
            fcCtxFree(&mc);
            return true;
        }
        id = (int64_t)num;
    }
    method = svJStr(msg, "method");
    params = fcJsonGet(msg, "params");
    if (!method) { if (id >= 0) svReplyError(S, id, "method", "no method"); fcCtxFree(&mc); return true; }
    if (params && params->kind != FJ_OBJ && params->kind != FJ_NULL) { if (id >= 0) svReplyError(S, id, "params", "params"); fcCtxFree(&mc); return true; }
    if (params && params->kind == FJ_NULL) params = NULL;
    if (m->cancelled && id >= 0) { svReplyError(S, id, "cancelled", "cancelled"); fcCtxFree(&mc); return true; }
    if (S->shutdown && strcmp(method, "exit") != 0) { if (id >= 0) svReplyError(S, id, "method", "shut down"); fcCtxFree(&mc); return true; }
    S->lang.tmp = svNewCtx();
    /* (before anything is answered: what was saved meanwhile counts) */
    svLock(&S->mu);
    svRefreshProjects(S, strcmp(method, "diagnose") == 0 || strcmp(method, "checkProject") == 0 || strcmp(method, "close") == 0);
    svUnlock(&S->mu);
    FC_TRY(&mc) {
        const char* path = params ? svJStr(params, "path") : NULL;
        static const char* const withPath[] = { "open", "change", "close", "diagnose", "completion", "hover", "signature", "definition", "references", "symbols",
            "folding", "declarations", "inactive", "markupCompletion", "generate", "format", "tests", "rename", "move", "markupModel", "markupElements", NULL };
        int w;
        for (w = 0; withPath[w]; w++) if (strcmp(method, withPath[w]) == 0 && !path) fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
        if (strcmp(method, "initialize") == 0) {
            FcBuf b = {0};
            fcBufStr(&b, "{\"server\":\"forge-c\",\"protocol\":1,\"capabilities\":");
            svCapabilities(&b);
            fcBufChar(&b, '}');
            if (params && svJNum(params, "debounce", &num)) S->debounce = num >= 0 && num <= 600000 ? (int)num : num > 600000 ? 600000 : 0;
            svReply(S, id, b.p);
            fcBufFree(&b);
        } else if (strcmp(method, "shutdown") == 0) {
            S->shutdown = true;
            svLock(&S->mu);   /* (after the checks and analyses of earlier requests: every request before `shutdown` is answered before it) */
            while (S->checksBusy > 0 || S->asksBusy > 0) svCondWait(&S->checkDone, &S->mu, -1);
            svUnlock(&S->mu);
            svReply(S, id, "null");
        } else if (strcmp(method, "exit") == 0) {
            *exitCode = S->shutdown ? 0 : 1;
            keep = false;
        } else if (strcmp(method, "namespaceName") == 0) {
            /* the name of a namespace made from any text (the rule of the default namespace of a project: docs/tools/projects.md): `{"name":"Models.Data"}` -> `{"namespace":"Models.Data"}` */
            FcBuf b = {0};
            fcBufStr(&b, "{\"namespace\":");
            svJsonEsc(&b, pjNamespaceOfName(&mc, svJStr(params, "name")));
            fcBufChar(&b, '}');
            svReply(S, id, b.p);
            fcBufFree(&b);
        } else if (strcmp(method, "invalidate") == 0) {
            svLock(&S->mu);
            S->epoch++;
            svUnlock(&S->mu);
            svForgetImports(&S->lang);
            gxForgetStore();   /* (the generators of the installed packages, tools/generate.c) */
            svLock(&S->mu);
            S->forgetW = S->forgetC = true;   /* (each thread forgets its own before its next analysis) */
            svRescheduleProject(S, NULL);
            svUnlock(&S->mu);
        } else if (strcmp(method, "cancel") == 0) {
            /* (a queued request was marked by the reader; a running analysis finishes, its result is marked stale; a check queued or running on the check
             * thread ends at its next safe point - marked here too, for one this thread handed over after the reader looked) */
            if (params && svJNum(params, "id", &num) && num >= 0) { svLock(&S->mu); svCancelCheck(S, (int64_t)num); svUnlock(&S->mu); }
        } else if (strcmp(method, "open") == 0) {
            const char* text = svJStr(params, "text");
            SvDoc* d;
            if (!path || !text) fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
            svLock(&S->mu);
            d = svFindDoc(S, path);
            if (!d) {
                d = (SvDoc*)calloc(1, sizeof *d);
                d->path = svDup(path);
                if (S->ndocs == S->capDocs) { S->capDocs = S->capDocs ? S->capDocs * 2 : 8; S->docs = (SvDoc**)realloc(S->docs, sizeof(SvDoc*) * (size_t)S->capDocs); }
                S->docs[S->ndocs++] = d;
            }
            svTextUnref(d->text);
            d->text = svTextFromFc8(text);
            d->version = svJNum(params, "version", &num) ? (int)num : d->version + 1;
            free(d->project); d->project = svDup(svJStr(params, "project"));
            free(d->base); d->base = svDup(svJStr(params, "base"));
            svDefaultBase(d, S->lang.tmp);
            d->fxml = svJStr(params, "kind") && strcmp(svJStr(params, "kind"), "fxml") == 0;
            if (fcJsonGet(params, "includes")) { svFreeFiles(d->includes, d->nincludes); svFileList(&mc, fcJsonGet(params, "includes"), &d->includes, &d->nincludes); d->includesSet = true; }
            svSchedule(S, d);
            svRescheduleDependents(S, d);
            svUnlock(&S->mu);
        } else if (strcmp(method, "change") == 0) {
            SvDoc* d;
            FcJson* edits = fcJsonGet(params, "edits");
            const char* text = svJStr(params, "text");
            svLock(&S->mu);
            d = svFindDoc(S, path);
            if (!d) { svUnlock(&S->mu); fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "document"); }
            if (text) { svTextUnref(d->text); d->text = svTextFromFc8(text); }
            else if (edits && edits->kind == FJ_ARR) {
                FcU16 u = {0};
                if (svApplyEdits(edits, d->text, &u)) { svTextUnref(d->text); d->text = svTextNew(u.p, u.len); }
                else {
                    FcBuf b = {0};
                    fcBufStr(&b, "{\"method\":\"resync\",\"params\":{\"path\":");
                    svJsonEsc(&b, d->path);
                    fcBufStr(&b, "}}");
                    svSend(S, &b);
                    fcBufFree(&b);
                }
                fcU16Free(&u);
            }
            d->version = svJNum(params, "version", &num) ? (int)num : d->version + 1;
            if (fcJsonGet(params, "includes")) { svFreeFiles(d->includes, d->nincludes); svFileList(&mc, fcJsonGet(params, "includes"), &d->includes, &d->nincludes); d->includesSet = true; }
            if (fcJsonGet(params, "project")) { free(d->project); d->project = svDup(svJStr(params, "project")); }
            svSchedule(S, d);
            svRescheduleDependents(S, d);
            svUnlock(&S->mu);
        } else if (strcmp(method, "close") == 0) {
            int i;
            svLock(&S->mu);
            for (i = 0; i < S->ndocs; i++)
                if (svSamePath(S->docs[i]->path, path ? path : "")) {
                    SvDoc* d = S->docs[i];
                    S->docs[i] = S->docs[--S->ndocs];
                    d->touched = ++S->clock;
                    svRescheduleDependents(S, d);   /* (its text is the file's again: the other documents of its projects see that) */
                    svDocFree(S, d);
                    break;
                }
            svUnlock(&S->mu);
        } else if (strcmp(method, "project") == 0 || strcmp(method, "dropProject") == 0) {
            const char* key = svJStr(params, "key");
            SvProject* p;
            int i, k;
            if (!key) fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
            svLock(&S->mu);
            for (i = 0; i < S->nprojects; i++) if (strcmp(S->projects[i]->key, key) == 0) { svProjectFree(S->projects[i]); S->projects[i] = S->projects[--S->nprojects]; break; }
            if (strcmp(method, "project") == 0) {
                FcJson* libs = fcJsonGet(params, "libraries");
                const char* tc = svJStr(params, "typeChecking");
                p = (SvProject*)calloc(1, sizeof *p);
                p->key = svDup(key);
                p->stamp = (int)++S->clock;
                p->strict = tc && svEqIC(tc, "strict");
                p->ownImport = svJBool(params, "library") ? svDup(svJStr(params, "projectImport")) : NULL;
                p->projectFile = svDup(svJStr(params, "projectFile"));
                p->defines = svStrArray(fcJsonGet(params, "defines"), &p->ndefines);
                p->noWarn = svStrArray(fcJsonGet(params, "noWarn"), &p->nnoWarn);
                {
                    double iw = 0, fw = 0;
                    FcJson* aw = fcJsonGet(params, "arrayWidth");
                    int array = aw && aw->kind == FJ_NUM ? fcArrayWidthParse(fcFmt(&mc, "%d", (int)aw->n)) : aw && aw->kind == FJ_STR ? fcArrayWidthParse(aw->s) : 0;
                    svJNum(params, "intWidth", &iw);
                    svJNum(params, "floatWidth", &fw);
                    p->widths = svWidthsOf(iw ? (int)iw : FC_NULL_INT, fw ? (int)fw : FC_NULL_INT, array, svJStr(params, "engine"), svJStr(params, "target"), p->projectFile);
                }
                svUnlock(&S->mu);   /* (reading the files from the disk without the lock) */
                svFileList(&mc, fcJsonGet(params, "files"), &p->files, &p->nfiles);
                svAddPackages(p, fcJsonGet(params, "packages"));
                if (libs && libs->kind == FJ_ARR) {
                    p->libs = (SvPLib*)calloc((size_t)libs->items->count + 1, sizeof(SvPLib));
                    for (k = 0; k < libs->items->count; k++) {
                        FcJson* l = (FcJson*)libs->items->items[k];
                        SvPLib* pl = &p->libs[p->nlibs];
                        if (!svJStr(l, "import")) continue;
                        pl->import = svDup(svJStr(l, "import"));
                        pl->name = svDup(svJStr(l, "name") ? svJStr(l, "name") : pl->import);
                        pl->ns = svDup(svJStr(l, "namespace"));
                        pl->projectFile = svDup(svJStr(l, "projectFile"));
                        pl->inSolution = svJBool(l, "inSolution");
                        {   /* (as the plan writes a library: in its settings) */
                            FcJson* own = fcJsonGet(l, "settings");
                            FcJson* list = fcJsonGet(l, "noWarn");
                            if (!list && own && own->kind == FJ_OBJ) list = fcJsonGet(own, "noWarn");
                            pl->noWarn = svStrArray(list, &pl->nnoWarn);
                        }
                        pl->names = svStrArray(fcJsonGet(l, "names"), &pl->nnames);
                        if (pl->nnames == 0) { free(pl->names); pl->names = (char**)calloc(2, sizeof(char*)); pl->names[0] = svDup(pl->import); pl->nnames = 1; }
                        pl->requires = svStrArray(fcJsonGet(l, "requires"), &pl->nrequires);
                        svFileList(&mc, fcJsonGet(l, "files"), &pl->files, &pl->nfiles);
                        svAddPackages(p, fcJsonGet(l, "packages"));
                        p->nlibs++;
                    }
                }
                /* the generators of its libraries (and its own, a library) are known to the analysis from now on (tools/generate.c) */
                if (p->projectFile) gxRegisterProjectFile(p->projectFile);
                for (k = 0; k < p->nlibs; k++) if (p->libs[k].projectFile) gxRegisterProjectFile(p->libs[k].projectFile);
                svLock(&S->mu);
                if (S->nprojects == S->capProjects) { S->capProjects = S->capProjects ? S->capProjects * 2 : 4; S->projects = (SvProject**)realloc(S->projects, sizeof(SvProject*) * (size_t)S->capProjects); }
                S->projects[S->nprojects++] = p;
            }
            svRescheduleProject(S, key);
            svUnlock(&S->mu);
        } else if (strcmp(method, "diagnose") == 0) {
            /* (of texts an analysis was made of already: at once; else the analysis thread makes it, of the texts as they are now - an edit before the
             * request counts, one after it does not -, and the requests after this one do not wait for it) */
            SvDoc* d;
            SvJob* j;
            char* items;
            if (id < 0) fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
            svLock(&S->mu);
            d = svFindDoc(S, path);
            if (!d) { svUnlock(&S->mu); fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "document"); }
            j = svTakeJob(S, d);   /* (a scheduled analysis stays scheduled) */
            items = svRecall(S, d, j);
            if (items) {
                svReplyDiagnose(S, id, j->version, items);
                free(items);
                svFreeJob(j);
            } else {
                SvAsk* ask = (SvAsk*)calloc(1, sizeof *ask);
                if (!ask) fbOutOfMemory();
                ask->id = id;
                ask->job = j;
                if (S->aTail) S->aTail->next = ask; else S->aHead = ask;
                S->aTail = ask;
                S->asksBusy++;
                svCondSignal(&S->workCond);
            }
            svUnlock(&S->mu);
#ifdef SV_HAVE_MARKUP
        } else if (strcmp(method, "markupCompletion") == 0 && params && svJStr(params, "text") && !svFindDoc(S, path)) {
            /* (markupCompletion of a text that is not open: `text` - the designer of spark asks without opening the document) */
            FcBuf b = {0};
            FcU16 u = {0};
            const char* text = svJStr(params, "text");
            double at = 0;
            fcDecodeText((const uint8_t*)text, strlen(text), &u);
            if (svJNum(params, "offset", &at) && !(at >= 0 && at <= (double)u.len && at == (double)(int)at)) { fcU16Free(&u); fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params"); }
            fcBufStr(&b, "");
            svMarkupCompletionIn(S, u.p, u.len, (int)at, &b, svMarkupSources(S->lang.tmp, S, svMarkupProjectOf(S, path, params), NULL, path, u.p, u.len));
            fcU16Free(&u);
            svReply(S, id, b.p);
            fcBufFree(&b);
#endif
        } else if (strcmp(method, "completion") == 0 || strcmp(method, "hover") == 0 || strcmp(method, "signature") == 0 || strcmp(method, "definition") == 0
                   || strcmp(method, "references") == 0 || strcmp(method, "symbols") == 0 || strcmp(method, "folding") == 0 || strcmp(method, "declarations") == 0 || strcmp(method, "inactive") == 0
                   || strcmp(method, "markupCompletion") == 0 || strcmp(method, "rename") == 0 || strcmp(method, "move") == 0) {
            SvDoc* d = svFindDoc(S, path);
            FcBuf b = {0};
            FcJson* at = params ? fcJsonGet(params, "offset") : NULL;
            int offset = 0;
            if (!d) fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "document");
            /* (an offset is a whole number in the text: 0 ... its length in UTF-16 units; none: 0) */
            if (at && at->kind != FJ_NULL) {
                if (at->kind != FJ_NUM || !(at->n >= 0 && at->n <= (double)d->text->len) || at->n != (double)(int)at->n) fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
                offset = (int)at->n;
            }
            fcBufStr(&b, "");
            /* (rename: the new name is a name - a letter or `_`, letters, digits, `_` - and no keyword; else `params`) */
            if (strcmp(method, "rename") == 0 && !svIsNewName(svJStr(params, "newName"))) { fcBufFree(&b); fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params"); }
            /* (the scope of a rename or a move: `project`, `solution` or `path` with a `root`) */
            if ((strcmp(method, "rename") == 0 || strcmp(method, "move") == 0) && !svScopeParamsOk(params)) { fcBufFree(&b); fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params"); }
            if (strcmp(method, "move") == 0 && !(svJStr(params, "namespace") && svIsNamespaceName(svJStr(params, "namespace")))) { fcBufFree(&b); fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params"); }
            if (strcmp(method, "completion") == 0) svCompletionResult(S, d, offset, &b);
            else if (strcmp(method, "markupCompletion") == 0) svMarkupCompletion(S, d, offset, &b);
            else {
                if (strcmp(method, "inactive") == 0) {   /* (its symbols checked first: a bad `symbols`, `defines` or `target` is `params`) */
                    FcCtx probe;
                    bool fine;
                    fcCtxInit(&probe);
                    fine = svInactiveSymbols(&probe, params, probe.symbols);
                    fcCtxFree(&probe);
                    if (!fine) { fcBufFree(&b); fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params"); }
                }
                {
                    SvProject* dp = svFindProject(S, d->project);
                    svInactiveDefines = dp ? dp->defines : NULL;   /* (`inactive` without `defines`: those of the document's project) */
                    svInactiveDefineCount = dp ? dp->ndefines : 0;
                }
                svNavRequest(S, d, method, offset, params, &b);
            }
            svReply(S, id, b.p);
            fcBufFree(&b);
        } else if (strcmp(method, "checkProject") == 0) {
            if (id < 0) fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
            svQueueCheck(S, id, params, &mc);   /* (answered by the check thread) */
        } else if (strcmp(method, "format") == 0) {
            FcBuf b = {0};
            fcBufStr(&b, "");
            svFormatResult(S, params, &b, &mc);
            svReply(S, id, b.p);
            fcBufFree(&b);
        } else if (strcmp(method, "generate") == 0) {
            FcBuf b = {0};
            fcBufStr(&b, "");
            svGenerateResult(S, params, &b, &mc);
            svReply(S, id, b.p);
            fcBufFree(&b);
#ifdef SV_HAVE_MARKUP
        } else if (strcmp(method, "markupModel") == 0 || strcmp(method, "markupAttributes") == 0 || strcmp(method, "markupElements") == 0) {
            FcBuf b = {0};
            fcBufStr(&b, "");
            if (strcmp(method, "markupModel") == 0) svMarkupModel(S, params, &b, &mc);
            else if (strcmp(method, "markupElements") == 0) svMarkupElements(S, params, &b, &mc);
            else svMarkupAttributes(S, params, &b, &mc);
            svReply(S, id, b.p);
            fcBufFree(&b);
#endif
        } else if (strcmp(method, "tests") == 0) {
            FcBuf b = {0};
            fcBufStr(&b, "");
            svTestsResult(S, params, &b, &mc);
            svReply(S, id, b.p);
            fcBufFree(&b);
        } else if (strcmp(method, "preludeSource") == 0) {
            FcBuf b = {0};
            if (!params || !svJStr(params, "name")) fcThrow(&mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
            svPreludeSourceResult(S, svJStr(params, "name"), &b);
            svReply(S, id, b.p);
            fcBufFree(&b);
        } else {
            if (id >= 0) svReplyError(S, id, "method", fcFmt(&mc, "unknown method '%s'", method));
        }
    } FC_CATCH(&mc) {
        failed = true;
    } FC_END_TRY;
    if (failed && id >= 0) {
        const char* why = mc.err.message ? mc.err.message : "internal";
        svReplyError(S, id, strcmp(why, "document") == 0 ? "document" : strcmp(why, "params") == 0 ? "params" : "internal", why);
    }
    if (failed) svLog(S, "%s failed: %s", method, mc.err.message ? mc.err.message : "?");
    svFreeCtx(S->lang.tmp);
    S->lang.tmp = NULL;
    fcCtxFree(&mc);
    return keep;
}

static int svServe(int argc, char** argv, const char* prelude, const char* store) {
    SvServer* S = (SvServer*)calloc(1, sizeof *S);
    SvThread reader, worker, checker;
    int exitCode = 1, i;
    char preludeBuf[4096];
    S->debounce = 300;
    S->preludePath = prelude;
    S->storeRoot = store;
    for (i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--tables") == 0 && i + 1 < argc) { snprintf(preludeBuf, sizeof preludeBuf, "%s/prelude.fire", argv[++i]); S->preludePath = preludeBuf; }
        else if (strcmp(argv[i], "--packages") == 0 && i + 1 < argc) S->storeRoot = argv[++i];
        else if (strcmp(argv[i], "--debounce") == 0 && i + 1 < argc) S->debounce = atoi(argv[++i]);
        else if (strcmp(argv[i], "--log") == 0 && i + 1 < argc) S->log = fopen(argv[++i], "a");
    }
    gxSetFolders(S->preludePath, S->storeRoot);   /* (the generators of packages: tools/generate.c) */
    gxQuiet = true;
    svFatalLog = S->log;
    fcFatal = svFatal;
    svFatalSignals();
    svMutexInit(&S->mu);
    svMutexInit(&S->outMu);
    svCondInit(&S->workCond);
    svCondInit(&S->queueCond);
    svCondInit(&S->checkCond);
    svCondInit(&S->checkDone);
    svLangInit(&S->lang, S);
    svLangInit(&S->wlang, S);
    svLangInit(&S->clang, S);
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    svThreadStart(&reader, svReaderThread, S);
    svThreadStart(&worker, svAnalysisThread, S);
    svThreadStart(&checker, svCheckThread, S);
    for (;;) {
        SvMsg* m;
        bool go;
        svLock(&S->mu);
        while (!S->qHead) svCondWait(&S->queueCond, &S->mu, -1);
        m = S->qHead;
        S->qHead = m->next;
        if (!S->qHead) S->qTail = NULL;
        svUnlock(&S->mu);
        if (m->eof) { free(m); break; }
        go = svHandle(S, m, &exitCode);
        free(m->line);
        free(m);
        if (!go) break;
    }
    svLock(&S->mu);
    while (S->asksBusy > 0) svCondWait(&S->checkDone, &S->mu, -1);   /* (the end of stdin without `shutdown`: a `diagnose` before it is answered) */
    S->stopping = true;
    svCondSignal(&S->workCond);
    svCondSignal(&S->checkCond);
    svUnlock(&S->mu);
    svLog(S, "exit %d (%d analyses, %d remembered)", exitCode, S->analyses, S->remembered);
    fflush(stdout);
    /* the threads are not joined: a running analysis or the reader blocked in stdin end with the process (exit() would wait for the lock of
     * stdin the reader holds) */
    (void)reader; (void)worker; (void)checker;
    if (S->log) fclose(S->log);
#ifdef _WIN32
    ExitProcess((UINT)exitCode);
#else
    _exit(exitCode);
#endif
    return exitCode;
}

#include "serve_nav.c"
#ifdef SV_HAVE_MARKUP
#include "serve_markup.c"
#endif
