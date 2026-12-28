/* native/forge/tools/generate.c - the generators of packages (docs/spec/GENERATORS.md; docs/ROADMAP_IDE.md E8 "Generatoren und der Build"): a class of a
 * library that implements Forge.ISourceGenerator or Forge.IResourceConverter (the package `generator`, packages/generator) and is declared in the
 * library's project file (`generators`, project/generators.c). forge keeps a table of them - the installed packages' (their package.json) and the
 * libraries' of the projects it has loaded -, compiles a generator once into a program of the VM (cached by a hash of its sources), and runs it for a
 * file in a process of its own: `fire --sandbox` with a clean environment, a time limit, no files to write and (Linux) no network. Its result is kept by
 * the hash of the input (in `obj/generated/` of the project of the file). The places that run the built-in generators run these too: `#include` of a
 * generated file (preprocessor.c: fmIsGenerated/fmGenerateScript of biscuitgenerator.c), the sources of a project (workspace.c: pjTryReadSource,
 * projectmodel.c: pjIsSourceFile/pjIsMarkupFile), the resources (model/command.c: fcResourceAdded), the analysis of `forge serve` (the same
 * preprocessor) and `forge generate` / `forge generators` below.
 *
 * Why a process and not libfirevm in forge: the VM's runtime is the process's (one run at a time, EMBED.md), a generator that hangs or crashes would
 * take forge or `forge serve` with it, and libfirevm is a build of its own (75 s); `fire` is next to forge anyway. What it costs: a process per file
 * that is not in the cache (some 20 ms).
 *
 * The sandbox: (1) the program is checked when it is compiled - it may import only packages without natives (no files, network, processes), embed no
 * files of its own (`new Resource`) and use no graphics; (2) the VM runs with --sandbox (no native library is loaded: `Library.Load` fails);
 * (3) the process gets an empty environment, an empty folder, no file it may write (RLIMIT_FSIZE 0), a CPU limit and a wall-clock limit
 * (FIRE_GENERATOR_TIMEOUT, 60 s), and on Linux a network namespace of its own when the kernel allows one (unshare without privileges). */

#ifdef _WIN32
#define gxPid() ((long)GetCurrentProcessId())
static CRITICAL_SECTION gxMu;
static void gxMuInit(void) { InitializeCriticalSection(&gxMu); }
static void gxLock(void) { EnterCriticalSection(&gxMu); }
static void gxUnlock(void) { LeaveCriticalSection(&gxMu); }
#else
#include <sys/resource.h>
#include <signal.h>
#define gxPid() ((long)getpid())
#if defined(__linux__)
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif
static pthread_mutex_t gxMu;
static void gxMuInit(void) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&gxMu, &a);
    pthread_mutexattr_destroy(&a);
}
static void gxLock(void) { pthread_mutex_lock(&gxMu); }
static void gxUnlock(void) { pthread_mutex_unlock(&gxMu); }
#endif

/* the table and what lives as long as the process (under gxMu) */
static bool gxReady;
static FcCtx gxArena;                 /* the declarations, the programs */
static FcList* gxDecls;               /* GxDecl*: the libraries of projects first (newest first), then the installed packages */
static const char* gxScannedStore;    /* the store whose packages are in the table */
static const char* gxPreludePath;     /* the prelude and the store of this forge (fcCliMain, serve, the library) */
static const char* gxStorePath;
static int gxDepth;                   /* > 0: a generator is being compiled - the generators of packages are off (its own files are plain fire) */
static FcDict* gxPrograms;            /* key -> GxProgram* */
static int gxRuns;                    /* (a name for each run's folder) */
static bool gxQuiet;                  /* the warnings of generators are not written to stderr (serve: its stderr stays empty) */

static void gxInit(void) {
    if (gxReady) return;
    gxReady = true;
    gxMuInit();
    fcCtxInit(&gxArena);
    gxDecls = fcListNew(&gxArena);
    gxPrograms = fcDictNew(&gxArena, FC_KEY_STR);
}
static bool gxOff(void) { const char* e = getenv("FIRE_GENERATORS"); return e && (streq0(e, "off") || streq0(e, "0")); }
/* the folders this forge reads (called before any thread starts) */
static void gxSetFolders(const char* prelude, const char* store) {
    gxInit();
    gxLock();
    gxPreludePath = prelude ? fcStr(&gxArena, prelude) : NULL;
    if (!store || !gxStorePath || !streq0(store, gxStorePath)) gxScannedStore = NULL;
    gxStorePath = store ? fcStr(&gxArena, store) : NULL;
    pjStoreRoot = gxStorePath;   /* (the sources of the packages a markup file names: project/linkplan.c) */
    gxUnlock();
}
/* the installed packages changed (serve: `invalidate`) */
static void gxForgetStore(void) { gxInit(); gxLock(); gxScannedStore = NULL; gxUnlock(); }

/* ---- the table ---- */
static void gxRemoveWhere(const char* projectFile) {
    int i;
    for (i = gxDecls->count - 1; i >= 0; i--) {
        const GxDecl* d = (const GxDecl*)gxDecls->items[i];
        if (projectFile ? (d->projectFile && streq0(d->projectFile, projectFile)) : !d->projectFile) fcListRemoveAt(gxDecls, i);
    }
}
static void gxScanStore(void) {
    FcCtx* a = &gxArena;
    FcList* dirs;
    DIR* d;
    struct dirent* e;
    int i, k;
    if (!gxStorePath || (gxScannedStore && streq0(gxScannedStore, gxStorePath))) return;
    gxScannedStore = gxStorePath;
    gxRemoveWhere(NULL);
    dirs = fcListNew(a);
    if (!(d = opendir(gxStorePath))) return;
    while ((e = readdir(d)) != NULL) if (e->d_name[0] != '.') fcListAdd(a, dirs, (void*)nbCombine(a, gxStorePath, e->d_name));
    closedir(d);
    if (dirs->count > 1) qsort(dirs->items, (size_t)dirs->count, sizeof(void*), fcCmpIgnoreCase);
    for (i = 0; i < dirs->count; i++) {
        const char* dir = (const char*)dirs->items[i];
        size_t n = 0;
        uint8_t* text = fbReadFile(nbCombine(a, dir, "package.json"), &n);
        FjError error;
        const FjValue* root;
        const FjValue* imports;
        FcList* decls;
        if (!text) continue;
        if (!strstr((const char*)fcStrN(a, (const char*)text, n), "\"generators\"")) { free(text); continue; }
        root = fjParse(a, fcStrN(a, (const char*)text, n), &error, NULL);
        free(text);
        if (!root || root->kind != FJK_OBJECT) continue;
        decls = gxParseDecls(a, fjProp(root, "generators"), "", NULL);
        imports = fjProp(root, "imports");
        for (k = 0; k < decls->count; k++) {
            GxDecl* x = (GxDecl*)decls->items[k];
            x->package = gxStr(root, "name") ? gxStr(root, "name") : nbFileName(dir);
            x->dir = dir;
            x->projectFile = NULL;
            if (!x->import && imports && imports->kind == FJK_ARRAY && imports->items->count > 0) x->import = gxStr((const FjValue*)imports->items->items[0], "name");
            fcListAdd(a, gxDecls, x);
        }
    }
}
/* the generators of a library project (pjLoadProject): they replace those it had */
static void gxRegisterProject(const PjProject* p) {
    FcCtx* a = &gxArena;
    FcBuf b = {0};
    FjError error;
    const FjValue* copy;
    FcList* decls;
    int i;
    if (gxOff()) return;
    gxInit();
    gxLock();
    gxRemoveWhere(p->filePath);
    if (p->generators && p->type == PJ_LIBRARY) {
        fcBufStr(&b, "");
        fjWrite(&b, p->generators);
        copy = fjParse(a, fcStr(a, b.p), &error, NULL);
        fcBufFree(&b);
        decls = gxParseDecls(a, copy, "", NULL);
        for (i = decls->count - 1; i >= 0; i--) {
            GxDecl* x = (GxDecl*)decls->items[i];
            x->package = fcStr(a, p->name);
            x->dir = fcStr(a, p->directory);
            x->projectFile = fcStr(a, p->filePath);
            if (!x->import) x->import = fcStr(a, pjImportName(a, p));
            fcListInsert(a, gxDecls, 0, x);
        }
    }
    gxUnlock();
}
/* (serve: the project file of a library of a `project` message) */
static void gxRegisterProjectFile(const char* path) {
    FcCtx t;
    fcCtxInit(&t);
    FC_TRY(&t) {
        gxRegisterProject(pjProjectLoad(&t, path));
    } FC_CATCH(&t) {
    } FC_END_TRY;
    fcCtxFree(&t);
}
static bool gxIsBuiltinSource(const char* path) { return fmIsUiMarkup(path) || fmIsBiscuit(path) || fmIsDataModel(path); }
/* the declaration that takes a file (under gxMu; NULL: none) */
static const GxDecl* gxFindLocked(const char* path, bool resource) {
    int i;
    if (gxDepth > 0) return NULL;
    gxScanStore();
    for (i = 0; i < gxDecls->count; i++) {
        const GxDecl* d = (const GxDecl*)gxDecls->items[i];
        if (d->resource == resource && gxDeclTakes(d, path)) return d;
    }
    return NULL;
}
static const GxDecl* gxFind(const char* path, bool resource) {
    const GxDecl* d;
    if (gxOff()) return NULL;
    gxInit();
    if (resource ? mdIsModelSource(path) : gxIsBuiltinSource(path)) return NULL;
    gxLock();
    d = gxFindLocked(path, resource);
    gxUnlock();
    return d;
}
/* does a generator of a package make fire source of the file? (fmIsGenerated, pjIsSourceFile, pjIsMarkupFile) */
static bool gxIsGeneratedFile(const char* path) { return gxFind(path, false) != NULL; }
/* which generator makes the source of a file (`plan --json`): fxml, biscuit, fdata or the class; NULL: none */
static const char* gxGeneratorOf(FcCtx* c, const char* path) {
    const GxDecl* d;
    if (fmIsUiMarkup(path)) return "fxml";
    if (fmIsBiscuit(path)) return "biscuit";
    if (fmIsDataModel(path)) return "fdata";
    d = gxFind(path, false);
    return d ? fcStr(c, d->className) : NULL;
}

/* ---- the program of a generator ---- */
typedef struct GxProgram { const char* key; const char* folder; uint8_t* bytes; size_t n; const char* error; const char* requestMark; const char* inputMark; } GxProgram;

static const char* gxLocalData(FcCtx* c) {
    const char* xdg = getenv("XDG_DATA_HOME");
    const char* home = getenv("HOME");
#ifdef _WIN32
    const char* local = getenv("LOCALAPPDATA");
    if (local && *local) return local;
#endif
#ifdef __APPLE__
    if (home && *home) return fcFmt(c, "%s/Library/Application Support", home);
#endif
    if (xdg && nbIsRooted(xdg)) return xdg;
    if (home && *home) return nbCombine(c, home, ".local/share");
    return nbTempPath(c);
}
static const char* gxCacheRoot(FcCtx* c) {
    const char* e = getenv("FIRE_GENERATOR_CACHE");
    if (e && *e) return e;
    return nbCombine(c, nbCombine(c, nbCombine(c, gxLocalData(c), "fire"), "cache"), "generators");
}
static bool gxHashableFile(const char* name) {
    static const char* const exts[] = { ".fire", ".fi", ".fic", ".script", ".fireproj", ".json", NULL };
    size_t n = strlen(name);
    int i;
    for (i = 0; exts[i]; i++) { size_t e = strlen(exts[i]); if (n > e && gxIEq(name + n - e, exts[i])) return true; }
    return false;
}
/* the files of a folder that make the program (fire sources, project files, descriptions), below it, by name */
static void gxHashTree(FcCtx* c, FcSha256* h, const char* dir, int depth) {
    FcList* names = fcListNew(c);
    DIR* d;
    struct dirent* e;
    int i;
    if (depth > 8 || !(d = opendir(dir))) return;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' || streq0(e->d_name, "bin") || streq0(e->d_name, "obj") || (depth == 0 && (streq0(e->d_name, "out") || streq0(e->d_name, "pub"))) || streq0(e->d_name, "lib") || streq0(e->d_name, "node_modules")) continue;
        fcListAdd(c, names, (void*)fcStr(c, e->d_name));
    }
    closedir(d);
    if (names->count > 1) qsort(names->items, (size_t)names->count, sizeof(void*), fcCmpOrdinal);
    for (i = 0; i < names->count; i++) {
        const char* path = nbCombine(c, dir, (const char*)names->items[i]);
        if (nbDirExists(path)) gxHashTree(c, h, path, depth + 1);
        else if (gxHashableFile((const char*)names->items[i])) {
            size_t n = 0;
            uint8_t* body = fbReadFile(path, &n);
            fcShaUpdate(h, (const uint8_t*)path, strlen(path));
            fcShaUpdate(h, (const uint8_t*)"\n", 1);
            if (body && n) fcShaUpdate(h, body, n);
            free(body);
        }
    }
}
/* a library project and the projects it references (their folders) */
static void gxHashProject(FcCtx* c, FcSha256* h, const char* projectFile, FcDict* seen, int depth) {
    PjProject* volatile p = NULL;
    int i;
    if (depth > 16 || !fcSetAdd(seen, projectFile)) return;
    FC_TRY(c) {
        p = pjProjectLoad(c, projectFile);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
    } FC_END_TRY;
    if (!p) return;
    gxHashTree(c, h, p->directory, 0);
    for (i = 0; i < p->references->count; i++) {
        const PjReference* r = (const PjReference*)p->references->items[i];
        if (pjRefIsProject(r)) gxHashProject(c, h, pjFull(c, pjReplaceChar(c, r->project, '\\', '/'), p->directory), seen, depth + 1);
    }
}
/* every installed package by its description (an update, an install: a new program - the imports of the generator are among them) */
static void gxHashPackages(FcCtx* c, FcSha256* h, const char* store) {
    FcList* names = fcListNew(c);
    struct stat st;
    struct dirent* e;
    DIR* dir = store ? opendir(store) : NULL;
    int i;
    if (!dir) return;
    while ((e = readdir(dir)) != NULL) if (e->d_name[0] != '.') fcListAdd(c, names, (void*)fcStr(c, e->d_name));
    closedir(dir);
    if (names->count > 1) qsort(names->items, (size_t)names->count, sizeof(void*), fcCmpOrdinal);
    for (i = 0; i < names->count; i++) {
        const char* json = nbCombine(c, nbCombine(c, store, (const char*)names->items[i]), "package.json");
        const char* text;
        if (stat(json, &st) != 0) continue;
        text = fcFmt(c, "package %s %lld %lld\n", (const char*)names->items[i], (long long)st.st_size, (long long)st.st_mtime);
        fcShaUpdate(h, (const uint8_t*)text, strlen(text));
    }
}
/* the key of a generator's program: forge's VM, the prelude, the declaration, the sources of the library (and of `generator`), what is installed */
static const char* gxProgramKey(FcCtx* c, const GxDecl* d) {
    FcSha256 h;
    size_t n = 0;
    uint8_t* prelude = gxPreludePath ? fbReadFile(gxPreludePath, &n) : NULL;
    const char* text;
    fcShaInit(&h);
    text = fcFmt(c, "fire generator program 1\nvm %s\nclass %s\nimport %s\noutput %s\n", nbNativeRoot ? nvSourceKey(c) : "-", d->className, d->import ? d->import : "-", d->resource ? "resource" : "source");
    fcShaUpdate(&h, (const uint8_t*)text, strlen(text));
    if (prelude && n) fcShaUpdate(&h, prelude, n);
    free(prelude);
    if (d->projectFile) gxHashProject(c, &h, d->projectFile, fcDictNew(c, FC_KEY_STR), 0);
    else gxHashTree(c, &h, d->dir, 0);
    gxHashPackages(c, &h, gxStorePath);
    return fcShaHex(c, &h);
}
/* what the program of a generator may not do: the reason, NULL when it is fine (the program's imports and resources) */
static const char* gxSandboxProblem(FcCtx* c, const FcLinked* linked, FcStore* store) {
    FC_DICT_EACH(linked->nativeImports, e) {
        const char* k = (const char*)e->key;
        if (streq0(k, "print") || streq0(k, "reflection") || streq0(k, "linq")) continue;
        if (fcStartsWith(k, "pkg:")) {
            FcPkgImport* pi = store ? fcStoreFindKey(c, store, k) : NULL;
            if (pi && !pi->hasNative && !pi->overlay) continue;
            return fcFmt(c, "it imports '%s', a package with natives of its own (files, network, processes and devices are not for generators)", k + 4);
        }
        return fcFmt(c, "it uses '%s' (graphics and windows are not for generators)", k);
    }
    if (linked->packageNatives && linked->packageNatives->count > 0) return "it calls natives of packages";
    if (linked->graphicsNatives) return "it uses graphics";
    if (linked->program->resources->count != 2) return "it embeds files of its own (`new Resource`): a generator gets its input and nothing else";
    return NULL;
}
static size_t gxFind1(const uint8_t* p, size_t n, const char* s, int* count) {
    size_t k = strlen(s), i, at = (size_t)-1;
    *count = 0;
    for (i = 0; i + k <= n; i++) if (p[i] == (uint8_t)s[0] && memcmp(p + i, s, k) == 0) { if (at == (size_t)-1) at = i; (*count)++; }
    return at;
}
/* the program of a declaration: from memory, from the cache, or compiled now (under gxMu) */
static GxProgram* gxProgramFor(const GxDecl* d) {
    FcCtx* a = &gxArena;
    FcCtx step;
    const char* volatile key;
    const char* folder;
    GxProgram* p;
    size_t n = 0;
    uint8_t* bytes;
    const char* volatile error = NULL;
    fcCtxInit(&step);
    key = fcStr(a, gxProgramKey(&step, d));
    p = (GxProgram*)fcDictGet(gxPrograms, key);
    if (p) { fcCtxFree(&step); return p; }
    p = (GxProgram*)fcAlloc(a, sizeof *p);
    p->key = key;
    folder = nbCombine(a, nbCombine(a, gxCacheRoot(a), "programs"), fcStrN(a, key, 32));
    p->folder = folder;
    p->requestMark = fcFmt(a, "FIRE-GENERATOR-REQUEST-%.24s", key);
    p->inputMark = fcFmt(a, "FIRE-GENERATOR-INPUT---%.24s", key);
    fcDictPut(gxPrograms, key, p);
    /* the cache: a program, or the reason it could not be made (not tried again for the same sources) */
    if ((bytes = fbReadFile(nbCombine(a, folder, "program.fbc"), &n)) != NULL) { p->bytes = bytes; p->n = n; fcCtxFree(&step); return p; }
    if ((bytes = fbReadFile(nbCombine(a, folder, "error.txt"), &n)) != NULL) { p->error = fcStrN(a, (const char*)bytes, n); free(bytes); fcCtxFree(&step); return p; }
    nbMkdirs(a, folder);
    {
        void (*report)(const FcDiagnostic*) = fcOnReport;
        void (*monitor)(int, const char*, int, int) = fcMonitorStepHook;
        const char* proj = nbCombine(a, folder, "generator.fireproj");
        const char* driver = nbCombine(a, folder, "generator.fire");
        FcBuf b = {0};
        fcOnReport = NULL;
        fcMonitorStepHook = NULL;
        gxDepth++;
        fcBufStr(&b, "");
        fcBufStr(&b, "{\n  \"format\": 1,\n  \"name\": \"generator-host\",\n  \"type\": \"exe\",\n  \"files\": [\"generator.fire\"]");
        if (d->projectFile) { fcBufStr(&b, ",\n  \"references\": [{\"project\": "); fjEscape(&b, d->projectFile, true); fcBufStr(&b, "}]"); }
        fcBufStr(&b, "\n}\n");
        nbWriteText(a, proj, fcStr(a, b.p));
        b.len = 0;
        fcBufFmt(&b, "// the program forge runs for the generator %s of %s (tools/generate.c)\n#import \"generator\"\n", d->className, d->package);
        if (d->import && !gxIEq(d->import, "generator")) fcBufFmt(&b, "#import \"%s\"\n", d->import);
        fcBufFmt(&b, "Forge.GeneratorHost.Run(new %s(), new Resource(\"request.bin\"), new Resource(\"input.bin\"))\n", d->className);
        nbWriteText(a, driver, fcStr(a, b.p));
        fcBufFree(&b);
        nbWriteText(a, nbCombine(a, folder, "request.bin"), p->requestMark);
        nbWriteText(a, nbCombine(a, folder, "input.bin"), p->inputMark);
        step.collecting = true;
        FC_TRY(&step) {
            PjWorkspace* w = pjWorkspaceOpen(&step, proj);
            PjPlan* plan = pjPlanOrThrow(w, pjStartup(w));
            PjLinkIn in;
            FcStore* store = NULL;
            FcLinked* linked;
            const char* problem;
            FcBuf program = {0};
            memset(&in, 0, sizeof in);
            in.plan = plan; in.prelude = gxPreludePath; in.storeRoot = gxStorePath; in.modeOverride = -1; in.storeOut = &store;
            linked = pjLink(&step, &in, NULL);
            problem = gxSandboxProblem(&step, linked, store);
            if (problem) error = fcFmt(a, "%s", problem);
            else {
                int nr = 0, ni = 0;
                fcProgramFileWrite(&step, linked, true, &program);
                gxFind1((const uint8_t*)program.p, program.len, p->requestMark, &nr);
                gxFind1((const uint8_t*)program.p, program.len, p->inputMark, &ni);
                if (nr != 1 || ni != 1) error = "the program of the generator does not carry its request once (a generator may not name it)";
                else {
                    p->bytes = (uint8_t*)malloc(program.len);
                    if (!p->bytes) fbOutOfMemory();
                    memcpy(p->bytes, program.p, program.len);
                    p->n = program.len;
                }
            }
            fcBufFree(&program);
        } FC_CATCH(&step) {
            FcBuf m = {0};
            FcList* diags = fcDiagnosticsOf(&step, &step.err, NULL);
            int i;
            fcBufStr(&m, "it does not compile:");
            for (i = 0; i < diags->count; i++) { fcBufStr(&m, "\n  "); fcDiagLogLine(&m, (const FcDiagnostic*)diags->items[i]); while (m.len && m.p[m.len - 1] == '\n') m.p[--m.len] = 0; }
            if (diags->count == 0) fcBufFmt(&m, " %s", step.err.message ? step.err.message : "?");
            error = fcStr(a, m.p);
            fcBufFree(&m);
        } FC_END_TRY;
        gxDepth--;
        fcOnReport = report;
        fcMonitorStepHook = monitor;
    }
    if (error) { p->error = error; nbWriteText(a, nbCombine(a, folder, "error.txt"), error); }
    else nbWriteBytes(a, nbCombine(a, folder, "program.fbc"), p->bytes, p->n);
    fcCtxFree(&step);
    return p;
}

/* ---- a run ---- */
typedef struct GxDiag { const char* severity; int line; int column; const char* message; const char* code /* E8014 of the markup; NULL: GEN */; } GxDiag;
typedef struct GxResult { bool ok; uint8_t* data; size_t n; FcList* diags /* GxDiag* */; const char* log; bool cached; const char* generator; bool resource; } GxResult;
static void gxAddDiag(FcCtx* c, GxResult* r, const char* severity, int line, int column, const char* message) {
    GxDiag* d = (GxDiag*)fcAlloc(c, sizeof *d);
    d->severity = severity; d->line = line; d->column = column; d->message = message;
    fcListAdd(c, r->diags, d);
}
static const char* gxEscape(FcCtx* c, const char* s) {
    FcBuf b = {0};
    fcBufStr(&b, "");
    for (; *s; s++) {
        if (*s == '\\') fcBufStr(&b, "\\\\");
        else if (*s == '\n') fcBufStr(&b, "\\n");
        else if (*s == '\r') fcBufStr(&b, "\\r");
        else fcBufChar(&b, *s);
    }
    return fcBufDone(c, &b);
}
static const char* gxUnescape(FcCtx* c, const char* s, size_t n) {
    FcBuf b = {0};
    size_t i;
    fcBufStr(&b, "");
    for (i = 0; i < n; i++) {
        if (s[i] == '\\' && i + 1 < n) { i++; fcBufChar(&b, s[i] == 'n' ? '\n' : s[i] == 'r' ? '\r' : s[i]); }
        else fcBufChar(&b, s[i]);
    }
    return fcBufDone(c, &b);
}
/* the folder of the results: obj/generated of the project of the file (the nearest folder with a .fireproj above it), else the cache */
static const char* gxResultFolder(FcCtx* c, const char* path) {
    const char* dir = fcDirectoryName(c, pjFull(c, path, "."));
    int depth;
    for (depth = 0; dir && *dir && depth < 32; depth++) {
        DIR* d = opendir(dir);
        struct dirent* e;
        bool found = false;
        const char* up;
        if (d) {
            while ((e = readdir(d)) != NULL) { size_t n = strlen(e->d_name); if (n > 9 && gxIEq(e->d_name + n - 9, ".fireproj")) { found = true; break; } }
            closedir(d);
        }
        if (found) return nbCombine(c, nbCombine(c, dir, "obj"), "generated");
        up = fcDirectoryName(c, dir);
        if (!up || streq0(up, dir)) break;
        dir = up;
    }
    return nbCombine(c, gxCacheRoot(c), "results");
}
/* the project the file belongs to, by name ("" when there is none) */
static const char* gxProjectNameOf(FcCtx* c, const char* path) {
    const char* folder = gxResultFolder(c, path);
    const char* dir;
    DIR* d;
    struct dirent* e;
    if (!fcEndsWith(folder, "/obj/generated")) return "";
    dir = fcStrN(c, folder, strlen(folder) - 14);
    if (!(d = opendir(dir))) return "";
    while ((e = readdir(d)) != NULL) {
        size_t n = strlen(e->d_name);
        if (n > 9 && gxIEq(e->d_name + n - 9, ".fireproj")) { const char* name = fcStrN(c, e->d_name, n - 9); closedir(d); return name; }
    }
    closedir(d);
    return "";
}
static const char* gxRequest(FcCtx* c, const GxDecl* d, const char* mark, const char* path) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    fcBufFmt(&b, "mark %s\npath %s\nproject %s\noutput %s\n", mark, gxEscape(c, path), gxEscape(c, gxProjectNameOf(c, path)), d->resource ? "resource" : "source");
    if (d->options) for (i = 0; i < d->options->items->count; i++)
        fcBufFmt(&b, "option %s=%s\n", gxEscape(c, (const char*)d->options->names->items[i]), gxEscape(c, gxOptionText((const FjValue*)d->options->items->items[i])));
    return fcBufDone(c, &b);
}
/* the program with the request and the input in place of the two marks */
static uint8_t* gxPatched(const GxProgram* p, const char* request, const uint8_t* input, size_t inputLen, size_t* outLen) {
    int count;
    size_t r = gxFind1(p->bytes, p->n, p->requestMark, &count);
    size_t i = gxFind1(p->bytes, p->n, p->inputMark, &count);
    size_t markLen = strlen(p->requestMark), reqLen = strlen(request);
    FcBuf b = {0};
    uint8_t* out;
    const uint8_t* parts[2];
    size_t at[2], lens[2], pos = 0;
    int k, first = r < i ? 0 : 1;
    at[0] = r; at[1] = i;
    parts[0] = (const uint8_t*)request; parts[1] = input;
    lens[0] = reqLen; lens[1] = inputLen;
    for (k = 0; k < 2; k++) {
        int which = k == 0 ? first : 1 - first;
        size_t start = at[which] - 1;   /* (the length before the mark: one byte, the mark is shorter than 128) */
        size_t v = lens[which];
        fcBufPut(&b, (const char*)p->bytes + pos, start - pos);
        while (v >= 0x80) { fcBufChar(&b, (char)(uint8_t)(v | 0x80)); v >>= 7; }
        fcBufChar(&b, (char)(uint8_t)v);
        if (lens[which]) fcBufPut(&b, (const char*)parts[which], lens[which]);
        pos = at[which] + markLen;
    }
    fcBufPut(&b, (const char*)p->bytes + pos, p->n - pos);
    out = (uint8_t*)malloc(b.len + 1);
    if (!out) fbOutOfMemory();
    memcpy(out, b.p, b.len);
    *outLen = b.len;
    fcBufFree(&b);
    return out;
}

/* ---- the limits of a generator's process (docs/spec/GENERATORS.md "Limits") ----
 * The time (wall clock and CPU), the memory (address space), the output (stdout and stderr together): the defaults (GX_DEFAULT_*), what the declaration
 * asks for ("limits"), FIRE_GENERATOR_TIMEOUT / _MEMORY / _OUTPUT over both (for a machine or a CI run); never more than GX_MOST_*. */
typedef struct GxLimits { int timeout; int memory; int output; } GxLimits;
static int gxEnvLimit(const char* name, int most) {
    const char* e = getenv(name);
    long v = e ? strtol(e, NULL, 10) : 0;
    return v > 0 ? (int)(v > most ? most : v) : 0;
}
static GxLimits gxLimitsOf(const GxDecl* d) {
    GxLimits l;
    int e;
    l.timeout = d && d->timeout > 0 ? d->timeout : GX_DEFAULT_TIMEOUT;
    l.memory = d && d->memory > 0 ? d->memory : GX_DEFAULT_MEMORY;
    l.output = d && d->output > 0 ? d->output : GX_DEFAULT_OUTPUT;
    if ((e = gxEnvLimit("FIRE_GENERATOR_TIMEOUT", GX_MOST_TIMEOUT)) > 0) l.timeout = e;
    if ((e = gxEnvLimit("FIRE_GENERATOR_MEMORY", GX_MOST_MEMORY)) > 0) l.memory = e;
    if ((e = gxEnvLimit("FIRE_GENERATOR_OUTPUT", GX_MOST_OUTPUT)) > 0) l.output = e;
    return l;
}

/* which limit ended the process: none, the time, the memory, the output */
typedef enum GxHit { GX_HIT_NONE, GX_HIT_TIME, GX_HIT_MEMORY, GX_HIT_OUTPUT } GxHit;
typedef struct GxProc { FcBuf out, err; int code; bool timedOut; bool started; GxHit hit; } GxProc;
/* (the VM says so when it gets no memory: fire.c outOfMemory) */
static bool gxBufHas(const FcBuf* b, const char* needle) {
    size_t n = strlen(needle), i;
    for (i = 0; b->p && i + n <= b->len; i++) if (memcmp(b->p + i, needle, n) == 0) return true;
    return false;
}
static bool gxSaysOutOfMemory(const GxProc* r) { return gxBufHas(&r->err, "out of memory") || gxBufHas(&r->err, "Out of memory") || gxBufHas(&r->err, "OutOfMemory"); }
/* takes what a pipe gave; false: the output is over the limit (the process is to be ended) */
static bool gxTake(GxProc* r, int k, const char* buf, size_t n, size_t most) {
    if (r->out.len + r->err.len + n > most) { r->hit = GX_HIT_OUTPUT; return false; }
    fcBufPut(k == 0 ? &r->out : &r->err, buf, n);
    return true;
}
#ifndef _WIN32
static void gxSpawn(const char* exe, const char* program, const char* cwd, GxLimits lim, GxProc* r) {
    int outPipe[2], errPipe[2];
    pid_t pid;
    int64_t deadline;
    struct timespec now;
    char endWith[64];
    char* argv[4];
    char* envp[3];
    size_t most = (size_t)lim.output * 1024 * 1024;
    memset(r, 0, sizeof *r);
    fcBufStr(&r->out, "");
    fcBufStr(&r->err, "");
    r->code = -1;
    if (pipe(outPipe) != 0) return;
    if (pipe(errPipe) != 0) { close(outPipe[0]); close(outPipe[1]); return; }
    snprintf(endWith, sizeof endWith, "FIRE_END_WITH_PARENT=%ld", gxPid());
    argv[0] = (char*)exe; argv[1] = (char*)"--sandbox"; argv[2] = (char*)program; argv[3] = NULL;
    envp[0] = endWith; envp[1] = (char*)"FIRE_GENERATOR=1"; envp[2] = NULL;
    pid = fork();
    if (pid < 0) { close(outPipe[0]); close(outPipe[1]); close(errPipe[0]); close(errPipe[1]); return; }
    if (pid == 0) {
        struct rlimit l;
        int fd, devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) { dup2(devnull, 0); close(devnull); }
        signal(SIGPIPE, SIG_DFL);   /* (forge ignores SIGPIPE: the child gets the default) */
        dup2(outPipe[1], 1);
        dup2(errPipe[1], 2);
        for (fd = 3; fd < 1024; fd++) close(fd);
        if (chdir(cwd) != 0) _exit(126);
        l.rlim_cur = l.rlim_max = (rlim_t)lim.timeout + 1;
        setrlimit(RLIMIT_CPU, &l);
        l.rlim_cur = l.rlim_max = 0;
        setrlimit(RLIMIT_FSIZE, &l);   /* (no file grows: a generator writes nothing but its output) */
        setrlimit(RLIMIT_CORE, &l);
        l.rlim_cur = l.rlim_max = (rlim_t)lim.memory * 1024 * 1024;   /* (the memory: the address space and the heap) */
        setrlimit(RLIMIT_AS, &l);
        setrlimit(RLIMIT_DATA, &l);
#if defined(__linux__)
        prctl(38 /* PR_SET_NO_NEW_PRIVS */, 1, 0, 0, 0);
#if defined(SYS_unshare)
        syscall(SYS_unshare, 0x10000000 /* CLONE_NEWUSER */ | 0x40000000 /* CLONE_NEWNET */);   /* (a network of its own, without interfaces; ignored where the kernel does not allow it) */
#endif
#endif
        execve(exe, argv, envp);
        _exit(127);
    }
    r->started = true;
    close(outPipe[1]);
    close(errPipe[1]);
    clock_gettime(CLOCK_MONOTONIC, &now);
    deadline = (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000 + (int64_t)lim.timeout * 1000;
    {
        struct pollfd fds[2];
        int live = 2, status = 0;
        fds[0].fd = outPipe[0]; fds[0].events = POLLIN;
        fds[1].fd = errPipe[0]; fds[1].events = POLLIN;
        while (live > 0) {
            int64_t left;
            int k, n;
            clock_gettime(CLOCK_MONOTONIC, &now);
            left = deadline - ((int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000);
            if (left <= 0) { r->timedOut = true; r->hit = GX_HIT_TIME; kill(pid, SIGKILL); break; }
            n = poll(fds, 2, (int)(left > 1000 ? 1000 : left));
            if (n < 0) { if (errno == EINTR) continue; break; }
            for (k = 0; k < 2; k++) {
                char buf[65536];
                ssize_t got;
                if (fds[k].fd < 0 || !(fds[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
                got = read(fds[k].fd, buf, sizeof buf);
                if (got > 0) { if (!gxTake(r, k, buf, (size_t)got, most)) { kill(pid, SIGKILL); live = 0; break; } }
                else { close(fds[k].fd); fds[k].fd = -1; live--; }
            }
        }
        if (fds[0].fd >= 0) close(fds[0].fd);
        if (fds[1].fd >= 0) close(fds[1].fd);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        r->code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
        if (r->hit == GX_HIT_NONE && WIFSIGNALED(status) && WTERMSIG(status) == SIGXCPU) { r->hit = GX_HIT_TIME; r->timedOut = true; }
        if (r->hit == GX_HIT_NONE && r->code != 0 && gxSaysOutOfMemory(r)) r->hit = GX_HIT_MEMORY;
    }
}
#else
/* Windows: the process in a job object - its memory (JOB_OBJECT_LIMIT_PROCESS_MEMORY), one process (no child of its own), killed when the job's handle
 * closes (forge ends: the generator ends too), the CPU time; the wall clock and the output as on POSIX (the pipes read here, the process ended at the limit). */
static void gxSpawn(const char* exe, const char* program, const char* cwd, GxLimits lim, GxProc* r) {
    FcCtx t;
    FcBuf line = {0};
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    SECURITY_ATTRIBUTES sa;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
    HANDLE outRead = NULL, outWrite = NULL, errRead = NULL, errWrite = NULL, job = NULL, nul;
    char env[512];
    const char* root = getenv("SystemRoot");
    size_t at = 0, most = (size_t)lim.output * 1024 * 1024;
    ULONGLONG deadline;
    DWORD code = 1;
    bool running = true;
    memset(r, 0, sizeof *r);
    fcBufStr(&r->out, "");
    fcBufStr(&r->err, "");
    r->code = -1;
    fcCtxInit(&t);
    memset(&sa, 0, sizeof sa);
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&outRead, &outWrite, &sa, 0)) { fcCtxFree(&t); return; }
    if (!CreatePipe(&errRead, &errWrite, &sa, 0)) { CloseHandle(outRead); CloseHandle(outWrite); fcCtxFree(&t); return; }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
    nul = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = outWrite;
    si.hStdError = errWrite;
    /* the environment: as on POSIX, and SystemRoot (without it a process of Windows cannot start some of its own libraries) */
    at += (size_t)snprintf(env + at, sizeof env - at, "FIRE_END_WITH_PARENT=%ld", gxPid()) + 1;
    at += (size_t)snprintf(env + at, sizeof env - at, "FIRE_GENERATOR=1") + 1;
    if (root && strlen(root) < 300) at += (size_t)snprintf(env + at, sizeof env - at, "SystemRoot=%s", root) + 1;
    env[at] = 0;
    fcBufStr(&line, "");
    fwQuoteArg(&line, exe);
    fcBufStr(&line, " --sandbox ");
    fwQuoteArg(&line, program);
    job = CreateJobObjectA(NULL, NULL);
    if (job) {
        memset(&info, 0, sizeof info);
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
            | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION | JOB_OBJECT_LIMIT_PROCESS_TIME;
        info.BasicLimitInformation.ActiveProcessLimit = 1;
        info.BasicLimitInformation.PerProcessUserTimeLimit.QuadPart = (LONGLONG)(lim.timeout + 1) * 10000000LL;
        info.ProcessMemoryLimit = (SIZE_T)lim.memory * 1024 * 1024;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof info)) { CloseHandle(job); job = NULL; }
    }
    if (!job || !CreateProcessA(exe, line.p, NULL, NULL, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW, env, cwd, &si, &pi)) {
        if (job) CloseHandle(job);
        CloseHandle(outRead); CloseHandle(outWrite); CloseHandle(errRead); CloseHandle(errWrite);
        if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
        fcBufFree(&line);
        fcCtxFree(&t);
        return;
    }
    if (!AssignProcessToJobObject(job, pi.hProcess)) { TerminateProcess(pi.hProcess, 1); running = false; }
    else ResumeThread(pi.hThread);
    r->started = running;
    CloseHandle(outWrite);
    CloseHandle(errWrite);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    deadline = GetTickCount64() + (ULONGLONG)lim.timeout * 1000;
    for (;;) {
        HANDLE pipes[2];
        int k;
        bool any = false, open = false;
        pipes[0] = outRead; pipes[1] = errRead;
        for (k = 0; k < 2; k++) {
            DWORD avail = 0, got = 0;
            char buf[65536];
            if (!pipes[k]) continue;
            if (!PeekNamedPipe(pipes[k], NULL, 0, NULL, &avail, NULL)) { CloseHandle(pipes[k]); if (k == 0) outRead = NULL; else errRead = NULL; continue; }
            open = true;
            if (avail == 0) continue;
            if (ReadFile(pipes[k], buf, avail < sizeof buf ? avail : (DWORD)sizeof buf, &got, NULL) && got > 0) {
                any = true;
                if (!gxTake(r, k, buf, got, most)) { TerminateJobObject(job, 1); open = false; break; }
            }
        }
        if (r->hit == GX_HIT_OUTPUT || !open) break;
        if (GetTickCount64() >= deadline) { r->timedOut = true; r->hit = GX_HIT_TIME; TerminateJobObject(job, 1); break; }
        if (!any) Sleep(5);
    }
    if (outRead) CloseHandle(outRead);
    if (errRead) CloseHandle(errRead);
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &code);
    r->code = (int)code;
    if (r->hit == GX_HIT_NONE && code != 0) {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION acc;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION used;
        if (QueryInformationJobObject(job, JobObjectExtendedLimitInformation, &used, sizeof used, NULL) && used.PeakProcessMemoryUsed + 4 * 1024 * 1024 >= (SIZE_T)lim.memory * 1024 * 1024)
            r->hit = GX_HIT_MEMORY;
        else if (gxSaysOutOfMemory(r)) r->hit = GX_HIT_MEMORY;
        else if (QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &acc, sizeof acc, NULL) && acc.TotalUserTime.QuadPart >= (LONGLONG)lim.timeout * 10000000LL) {
            r->hit = GX_HIT_TIME; r->timedOut = true;
        }
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(job);   /* (KILL_ON_JOB_CLOSE: whatever is left of it ends) */
    fcBufFree(&line);
    fcCtxFree(&t);
}
#endif

/* the diagnostic of a limit the generator hit - with its name, the limit, and how to raise it */
static const char* gxLimitText(FcCtx* c, const char* generator, const GxProc* p, GxLimits lim) {
    switch (p->hit) {
        case GX_HIT_TIME: return fcFmt(c, "the generator %s did not end within %d s - the limit 'limits.timeout' of its declaration or FIRE_GENERATOR_TIMEOUT", generator, lim.timeout);
        case GX_HIT_MEMORY: return fcFmt(c, "the generator %s needed more than %d MB of memory - the limit 'limits.memory' of its declaration or FIRE_GENERATOR_MEMORY", generator, lim.memory);
        case GX_HIT_OUTPUT: return fcFmt(c, "the generator %s wrote more than %d MB of output - the limit 'limits.output' of its declaration or FIRE_GENERATOR_OUTPUT", generator, lim.output);
        default: return "";
    }
}
/* the result as the cache keeps it */
static void gxResultWrite(FcCtx* c, const char* file, const GxResult* r) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    fcBufFmt(&b, "FIREGEN 1\nok %d\n", r->ok ? 1 : 0);
    for (i = 0; i < r->diags->count; i++) {
        const GxDiag* d = (const GxDiag*)r->diags->items[i];
        fcBufFmt(&b, "diag %s %d %d %s\n", d->severity, d->line, d->column, gxEscape(c, d->message));
    }
    fcBufFmt(&b, "data %zu\n", r->n);
    if (r->n) fcBufPut(&b, (const char*)r->data, r->n);
    nbMkdirs(c, fcDirectoryName(c, file));
    nbWriteBytes(c, file, b.p, b.len);
    fcBufFree(&b);
}
static bool gxResultRead(FcCtx* c, const char* file, GxResult* r) {
    size_t n = 0, at = 0;
    uint8_t* b = fbReadFile(file, &n);
    bool ok = false;
    if (!b) return false;
    if (n < 10 || memcmp(b, "FIREGEN 1\n", 10) != 0) { free(b); return false; }
    at = 10;
    while (at < n) {
        size_t end = at;
        const char* line;
        while (end < n && b[end] != '\n') end++;
        line = fcStrN(c, (const char*)b + at, end - at);
        if (fcStartsWith(line, "ok ")) r->ok = line[3] == '1';
        else if (fcStartsWith(line, "diag ")) {
            char sev[16];
            int ln = 0, col = 0, used = 0;
            if (sscanf(line + 5, "%15s %d %d %n", sev, &ln, &col, &used) >= 3)
                gxAddDiag(c, r, fcStr(c, sev), ln, col, gxUnescape(c, line + 5 + used, strlen(line + 5 + used)));
        } else if (fcStartsWith(line, "data ")) {
            size_t len = (size_t)strtoull(line + 5, NULL, 10);
            if (end + 1 + len <= n) {
                r->data = (uint8_t*)fcAlloc(c, len + 1);
                if (len) memcpy(r->data, b + end + 1, len);
                r->data[len] = 0;
                r->n = len;
                ok = true;
            }
            break;
        }
        at = end + 1;
    }
    free(b);
    return ok;
}
static int gxHexValue(int ch) { return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1; }
/* what the program wrote: the lines with the mark, the result between them; the rest is the generator's own output (its log) */
static void gxParseOutput(FcCtx* c, const char* mark, const GxProc* p, GxResult* r, GxLimits lim) {
    const char* out = p->out.p ? p->out.p : "";
    size_t n = p->out.len, at = 0, markLen = strlen(mark);
    const char* endMark = fcFmt(c, "\n%s end", mark);
    bool ended = false, failed = false;
    FcBuf log = {0};
    fcBufStr(&log, "");
    while (at < n) {
        size_t end = at;
        while (end < n && out[end] != '\n') end++;
        if (end - at > markLen && memcmp(out + at, mark, markLen) == 0 && out[at + markLen] == ' ') {
            const char* rest = fcStrN(c, out + at + markLen + 1, end - at - markLen - 1);
            if (fcStartsWith(rest, "diag ")) {
                char sev[16];
                int ln = 0, col = 0, used = 0;
                if (sscanf(rest + 5, "%15s %d %d %n", sev, &ln, &col, &used) >= 3)
                    gxAddDiag(c, r, fcStr(c, sev), ln, col, gxUnescape(c, rest + 5 + used, strlen(rest + 5 + used)));
            } else if (streq0(rest, "failed")) failed = true;
            else if (streq0(rest, "result") || streq0(rest, "hex")) {
                /* the result runs to the last end mark */
                size_t from = end + 1, to = (size_t)-1, L = strlen(endMark), j;
                bool hex = streq0(rest, "hex");
                j = n >= L ? n - L + 1 : 0;
                while (j > from) { j--; if (memcmp(out + j, endMark, L) == 0) { to = j; break; } }   /* (an empty result: its line break is the end mark's) */
                if (to == (size_t)-1) break;
                if (hex) {
                    size_t m = (to - from) / 2, j;
                    r->data = (uint8_t*)fcAlloc(c, m + 1);
                    for (j = 0; j < m; j++) r->data[j] = (uint8_t)(gxHexValue(out[from + 2 * j]) * 16 + gxHexValue(out[from + 2 * j + 1]));
                    r->n = m;
                } else {
                    r->data = (uint8_t*)fcAlloc(c, to - from + 1);
                    memcpy(r->data, out + from, to - from);
                    r->data[to - from] = 0;
                    r->n = to - from;
                }
                at = to + 1;
                continue;
            } else if (streq0(rest, "end")) ended = true;
        } else {
            fcBufPut(&log, out + at, end - at);
            fcBufChar(&log, '\n');
        }
        at = end + 1;
    }
    r->log = fcBufDone(c, &log);
    if (!ended || p->hit != GX_HIT_NONE) {
        const char* why = p->hit != GX_HIT_NONE ? gxLimitText(c, r->generator, p, lim)
                        : !p->started ? "the VM could not be started"
                        : fcFmt(c, "the generator ended without a result (exit code %d)%s%.*s", p->code, p->err.len ? ": " : "", (int)(p->err.len > 2000 ? 2000 : p->err.len), p->err.p ? p->err.p : "");
        while (*why && why[strlen(why) - 1] == '\n') why = fcStrN(c, why, strlen(why) - 1);
        gxAddDiag(c, r, "error", 0, 0, why);
        r->ok = false;
        return;
    }
    r->ok = !failed && r->data != NULL;
}
/* the diagnostics by line and column (stable: as the generator reported them otherwise) */
static void gxSortDiags(GxResult* r) {
    int i, k;
    for (i = 1; i < r->diags->count; i++) {
        GxDiag* x = (GxDiag*)r->diags->items[i];
        for (k = i; k > 0; k--) {
            const GxDiag* y = (const GxDiag*)r->diags->items[k - 1];
            if (y->line < x->line || (y->line == x->line && y->column <= x->column)) break;
            r->diags->items[k] = r->diags->items[k - 1];
        }
        r->diags->items[k] = x;
    }
}
/* runs the generator of a declaration for a file (its bytes): from the cache of results, else in the VM. Never throws. (Under gxMu.) */
static void gxExecute(FcCtx* c, const GxDecl* d, const char* path, const uint8_t* input, size_t n, GxResult* r) {
    GxProgram* p;
    FcSha256 h;
    const char* full = pjFull(c, path, ".");
    const char* request;
    const char* resultFile;
    const char* mark;
    memset(r, 0, sizeof *r);
    r->diags = fcListNew(c);
    r->generator = fcFmt(c, "%s (%s)", d->className, d->package);
    r->resource = d->resource;
    p = gxProgramFor(d);
    if (p->error) { gxAddDiag(c, r, "error", 0, 0, fcFmt(c, "the generator %s of '%s' cannot be used: %s", d->className, d->package, p->error)); return; }
    /* the result by the hash of the input (and of the program and the request without its mark) */
    request = gxRequest(c, d, "-", full);
    fcShaInit(&h);
    fcShaUpdate(&h, (const uint8_t*)p->key, strlen(p->key));
    fcShaUpdate(&h, (const uint8_t*)request, strlen(request));
    if (n) fcShaUpdate(&h, input, n);
    resultFile = nbCombine(c, gxResultFolder(c, full), fcFmt(c, "%s.gen", fcShaHex(c, &h)));
    if (gxResultRead(c, resultFile, r)) { r->cached = true; return; }
    r->diags = fcListNew(c);
    {
        FcBuf log = {0};
        const char* vmError = NULL;
        const char* vm;
        const char* run;
        uint8_t* bytes;
        size_t len = 0;
        GxProc proc;
        GxLimits lim;
        fcBufStr(&log, "");
        vm = nvLocate(c, 64, 64, &log, &vmError);
        fcBufFree(&log);
        if (!vm) { gxAddDiag(c, r, "error", 0, 0, fcFmt(c, "the VM for the generator %s is not there: %s", d->className, vmError ? vmError : "?")); return; }
        fcShaInit(&h);
        { const char* seed = fcFmt(c, "%s %ld %d %lld", p->key, gxPid(), gxRuns, (long long)time(NULL)); fcShaUpdate(&h, (const uint8_t*)seed, strlen(seed)); }
        mark = fcFmt(c, "@@gx%.20s", fcShaHex(c, &h));
        bytes = gxPatched(p, gxRequest(c, d, mark, full), input, n, &len);
        run = nbCombine(c, nbCombine(c, gxCacheRoot(c), "run"), fcFmt(c, "%ld-%d", gxPid(), ++gxRuns));
        nbMkdirs(c, run);
        nbWriteBytes(c, nbCombine(c, run, "program.fbc"), bytes, len);
        free(bytes);
        lim = gxLimitsOf(d);
        gxSpawn(vm, "program.fbc", run, lim, &proc);
        nbDeleteTree(c, run);
        gxParseOutput(c, mark, &proc, r, lim);
        gxSortDiags(r);
        if (proc.hit == GX_HIT_NONE && proc.started) gxResultWrite(c, resultFile, r);   /* (a limit hit is not kept: another limit may let it through) */
        fcBufFree(&proc.out);
        fcBufFree(&proc.err);
    }
}
/* a source generator for a file: the fire source (fc8); its errors are a MarkupException (FC_ERR_MARKUP, the lines of the input) like those of the
 * built-in generators, its warnings diagnostics of the context */
static const char* gxGenerateSource(FcCtx* c, const char* path, const uint16_t* text, int n) {
    const GxDecl* d;
    FcBuf utf8 = {0};
    GxResult r;
    FcList* errors = fcListNew(c);
    FcU16 u = {0};
    const char* out;
    int i;
    gxInit();
    gxLock();
    d = gxFindLocked(path, false);
    if (!d) { gxUnlock(); fmThrow1(c, 0, "no generator takes the file"); }
    fcBufStr(&utf8, "");
    fcOut8(&utf8, fc8FromU16(c, text, n));
    gxExecute(c, d, path, (const uint8_t*)utf8.p, utf8.len, &r);
    gxUnlock();
    fcBufFree(&utf8);
    for (i = 0; i < r.diags->count; i++) {
        const GxDiag* x = (const GxDiag*)r.diags->items[i];
        const char* m = x->column > 0 ? fcFmt(c, "%s (column %d)", x->message, x->column) : x->message;
        if (streq0(x->severity, "error")) fcListAdd(c, errors, fmDiag(c, x->line, m));
        else if (c->collecting && streq0(x->severity, "warning")) fcCollect(c, fcDiagNew(c, x->line, m, FC_SEV_WARNING, "GEN", pjFull(c, path, "."), x->column));
        else if (!gxQuiet && streq0(x->severity, "warning") && !fcNoWarnHas(c->noWarnNow, "GEN")) {
            /* (a context that collects no warnings - the plan of a project reads its sources: the warning goes to the error output at once) */
            FcBuf b = {0};
            fcBufStr(&b, "");
            fcDiagLogLine(&b, fcDiagNew(c, x->line, m, FC_SEV_WARNING, "GEN", pjFull(c, path, "."), x->column));
            fputs(b.p, stderr);
            fcBufFree(&b);
        }
    }
    if (!r.ok && errors->count == 0) fcListAdd(c, errors, fmDiag(c, 0, fcFmt(c, "the generator %s made nothing", d->className)));
    if (errors->count > 0) fmThrow(c, errors);
    fcDecodeText(r.data, r.n, &u);
    out = fc8FromU16(c, u.p, u.len);
    fcU16Free(&u);
    return out;
}
/* (the preprocessor: the MarkupException of a generator of a package at an `#include` as the error of its input - the file and the first line) */
_Noreturn static void gxThrowInputError(FcCtx* c, const char* fullPath) {
    const FmDiag* first = c->err.list && c->err.list->count > 0 ? (const FmDiag*)c->err.list->items[0] : NULL;
    const char* name = fcBaseName(fullPath);
    if (!first) fcThrow(c, FC_ERR_PRE, 0, 0, fullPath, fcFmt(c, "'%s': %s", name, c->err.message ? c->err.message : "?"));
    fcThrow(c, FC_ERR_PRE, 0, 0, fullPath, first->line > 0 ? fcFmt(c, "'%s': %s (line %d)", name, first->message, first->line) : fcFmt(c, "'%s': %s", name, first->message));
}
/* the patterns of the source generators of packages (the default files of a project take them too) */
static FcList* gxSourcePatterns(FcCtx* c) {
    FcList* r = fcListNew(c);
    int i, k;
    if (gxOff()) return r;
    gxInit();
    gxLock();
    if (gxDepth == 0) {
        gxScanStore();
        for (i = 0; i < gxDecls->count; i++) {
            const GxDecl* d = (const GxDecl*)gxDecls->items[i];
            if (!d->resource) for (k = 0; k < d->files->count; k++) if (!fcListHasStr(r, (const char*)d->files->items[k])) fcListAdd(c, r, (void*)fcStr(c, (const char*)d->files->items[k]));
        }
    }
    gxUnlock();
    return r;
}
/* a resource a converter of a package takes (fcResourceAdded): converted now, kept on the context for the linker; false: none takes it */
static bool gxConvertResource(FcCtx* c, const char* fullPath, const char* name) {
    const GxDecl* d = gxFind(fullPath, true);
    GxResult r;
    size_t n = 0;
    uint8_t* input;
    MdResource* res;
    int i;
    if (!d) return false;
    input = fbReadFile(fullPath, &n);
    if (!input) return false;   /* (the linker says that it cannot be read) */
    gxLock();
    gxExecute(c, d, fullPath, input, n, &r);
    gxUnlock();
    free(input);
    for (i = 0; i < r.diags->count; i++) {
        const GxDiag* x = (const GxDiag*)r.diags->items[i];
        if (streq0(x->severity, "error")) {
            fcThrow(c, FC_ERR_PRE, 0, 0, pjFull(c, fullPath, "."), fcFmt(c, "The resource '%s' cannot be converted by %s: %s%s", name, d->className, x->message,
                x->line > 0 ? fcFmt(c, " (line %d)", x->line) : ""));
        }
        if (c->collecting && streq0(x->severity, "warning")) fcCollect(c, fcDiagNew(c, x->line, fcFmt(c, "%s: %s", name, x->message), FC_SEV_WARNING, "GEN", pjFull(c, fullPath, "."), x->column));
    }
    if (!r.ok) fcThrow(c, FC_ERR_PRE, 0, 0, pjFull(c, fullPath, "."), fcFmt(c, "The resource '%s' cannot be converted by %s.", name, d->className));
    res = (MdResource*)fcAlloc(c, sizeof *res);
    res->path = fullPath;
    res->data = r.data;
    res->n = r.n;
    res->next = (MdResource*)c->modelResources;
    c->modelResources = res;
    return true;
}

/* ---- the table as JSON (`plan --json`, `generators --json`) ---- */
static void gxWriteBuiltin(PkW* w, const char* id, const char* title, const char* const* files, bool resource, const char* extension) {
    int i;
    pkWStart(w, '{');
    pkWName(w, "builtin"); pkWStr(w, id);
    pkWName(w, "title"); pkWStr(w, title);
    pkWName(w, "files"); pkWStart(w, '['); for (i = 0; files[i]; i++) pkWStr(w, files[i]); pkWEnd(w, ']');
    pkWName(w, "output"); pkWStr(w, resource ? "resource" : "source");
    if (extension) { pkWName(w, "extension"); pkWStr(w, extension); }
    pkWEnd(w, '}');
}
static void gxWriteTable(FcCtx* c, PkW* w, const char* (*path)(void* state, const char* p), void* state) {
    static const char* const fxml[] = { "*.fxml", NULL };
    static const char* const biscuit[] = { "*.biscuit", NULL };
    static const char* const fdata[] = { "*.fdata", NULL };
    static const char* const models[] = { "*.gltf", "*.glb", "*.fblocks", "*.fmesh", NULL };
    FcList* all = fcListNew(c);
    int i, k;
    pkWStart(w, '[');
    gxWriteBuiltin(w, "fxml", "Markup (FXML)", fxml, false, ".fire");
    gxWriteBuiltin(w, "biscuit", "Schematic", biscuit, false, ".fire");
    gxWriteBuiltin(w, "fdata", "Data model", fdata, false, ".fire");
    gxWriteBuiltin(w, "model", "Model", models, true, ".f3d");
    if (!gxOff()) {
        gxInit();
        gxLock();
        gxScanStore();
        for (i = 0; i < gxDecls->count; i++) fcListAdd(c, all, gxDecls->items[i]);
        gxUnlock();
    }
    for (i = 0; i < all->count; i++) {
        const GxDecl* d = (const GxDecl*)all->items[i];
        pkWStart(w, '{');
        pkWName(w, "class"); pkWStr(w, d->className);
        if (d->title) { pkWName(w, "title"); pkWStr(w, d->title); }
        pkWName(w, "files"); pkWStart(w, '['); for (k = 0; k < d->files->count; k++) pkWStr(w, (const char*)d->files->items[k]); pkWEnd(w, ']');
        pkWName(w, "output"); pkWStr(w, d->resource ? "resource" : "source");
        if (d->extension) { pkWName(w, "extension"); pkWStr(w, d->extension); }
        pkWName(w, "package"); pkWStr(w, d->package);
        pkWName(w, "import"); pkWStr(w, d->import);
        if (d->projectFile) { pkWName(w, "projectFile"); pkWStr(w, path ? path(state, d->projectFile) : d->projectFile); }
        else { pkWName(w, "installed"); pkWBool(w, true); }
        if (d->options) { pkWName(w, "options"); pkWValue(w, d->options); }
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
}

/* ---- `forge generate <file> [--overlay [<file>=]<text file>] [--project <file>] [-o <out>] [--json]` ---- */
static const char* gxB64(FcCtx* c, const uint8_t* p, size_t n) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    FcBuf b = {0};
    size_t i;
    fcBufStr(&b, "");
    for (i = 0; i + 2 < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | (uint32_t)p[i + 1] << 8 | p[i + 2];
        fcBufChar(&b, t[v >> 18]); fcBufChar(&b, t[(v >> 12) & 63]); fcBufChar(&b, t[(v >> 6) & 63]); fcBufChar(&b, t[v & 63]);
    }
    if (n - i == 1) { uint32_t v = (uint32_t)p[i] << 16; fcBufChar(&b, t[v >> 18]); fcBufChar(&b, t[(v >> 12) & 63]); fcBufStr(&b, "=="); }
    else if (n - i == 2) { uint32_t v = (uint32_t)p[i] << 16 | (uint32_t)p[i + 1] << 8; fcBufChar(&b, t[v >> 18]); fcBufChar(&b, t[(v >> 12) & 63]); fcBufChar(&b, t[(v >> 6) & 63]); fcBufChar(&b, '='); }
    return fcBufDone(c, &b);
}
/* the nearest project file above a file (NULL: none) */
static const char* gxProjectFileOf(FcCtx* c, const char* path) {
    const char* folder = gxResultFolder(c, path);
    const char* dir;
    DIR* d;
    struct dirent* e;
    const char* best = NULL;   /* (the first by name when a folder has several: the directory order is not the same everywhere) */
    if (!fcEndsWith(folder, "/obj/generated")) return NULL;
    dir = fcStrN(c, folder, strlen(folder) - 14);
    if (!(d = opendir(dir))) return NULL;
    while ((e = readdir(d)) != NULL) {
        size_t n = strlen(e->d_name);
        if (n > 9 && gxIEq(e->d_name + n - 9, ".fireproj") && (!best || strcmp(e->d_name, best) < 0)) best = fcStr(c, e->d_name);
    }
    closedir(d);
    return best ? nbCombine(c, dir, best) : NULL;
}
/* the declarations a markup file is bound against when the command line says which project it belongs to (`forge ui|generate <file.fxml> --project <file.fireproj>`,
 * docs/ROADMAP_FXML.md phase 7): the sources of the project and of its libraries, as the plan names them (serve hands the open project to Bind itself: svMarkupSources).
 * NULL: no project, a project that cannot be planned, or the markup of the packages only. The texts are kept in `held` until gxMarkupLeave. */
static FcList* gxMarkupEnter(FcCtx* c, const char* projectFile, FcList* volatile* held, FcList* volatile* old) {
    FcList* volatile sources = NULL;
    *held = fcListNew(c);
    *old = fmbContext;
    if (!projectFile) return NULL;
    gxInit();
    gxLock();   /* (the project model keeps a little state of the process while it sorts: pjPlanNoGenerate) */
    pjPlanNoGenerate = true;
    FC_TRY(c) {
        PjWorkspace* w = pjWorkspaceOpen(c, projectFile);
        PjLoaded* l = pjSelectProject(w, NULL);
        PjPlan* plan = pjPlanCreate(w, l, true);
        FcList* files = fcListNew(c);
        FcDict* seen = fcDictNew(c, FC_KEY_STR);
        int i, k;
        sources = fcListNew(c);
        for (i = 0; i < plan->sources->count; i++) fcListAdd(c, files, (void*)((const PjSource*)plan->sources->items[i])->path);
        for (i = 0; i < plan->libraries->count; i++) {
            const PjLibrary* lib = (const PjLibrary*)plan->libraries->items[i];
            for (k = 0; k < lib->sources->count; k++) fcListAdd(c, files, (void*)((const PjSource*)lib->sources->items[k])->path);
        }
        pjContextAdd(c, (FcList*)sources, *held, seen, files);
        pjPackageSources(c, (FcList*)sources, pjPackageSpecs(c, plan->packages, plan->libraries), pjStoreRoot);   /* (the classes of the packages it references) */
    } FC_CATCH(c) {
        pjPlanNoGenerate = false;
        gxUnlock();
        if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
        return NULL;
    } FC_END_TRY;
    pjPlanNoGenerate = false;
    gxUnlock();
    if (sources) fmbSetContext(sources);
    return sources;
}
static void gxMarkupLeave(FcList* sources, FcList* held, FcList* old) {
    int i;
    if (sources) fmbSetContext(old);
    for (i = 0; i < held->count; i++) { fcU16Free((FcU16*)held->items[i]); free(held->items[i]); }
}
/* the generation of one file by any generator (the built-in ones too): `forge generate`, serve's `generate` and the check of a project */
static void gxGenerateAny(FcCtx* c, const char* path, const uint8_t* bytes, size_t n, GxResult* r) {
    const GxDecl* d;
    memset(r, 0, sizeof *r);
    r->diags = fcListNew(c);
    if (gxIsBuiltinSource(path)) {
        FcU16 u = {0};
        const char* volatile script = NULL;
        fcDecodeText(bytes, n, &u);
        r->generator = fmIsUiMarkup(path) ? "fxml" : fmIsBiscuit(path) ? "biscuit" : "fdata";
        fmbLastWarnings = NULL;
        FC_TRY(c) {
            script = fmGenerateScript(c, path, u.p, u.len);
            /* (the problems that do not stop the translation - the lax binding mode: E8056 and the like - are warnings of the file, as `forge ui` and a build print them) */
            if (fmIsUiMarkup(path) && fmbLastWarnings) {
                int w;
                for (w = 0; w < fmbLastWarnings->count; w++) {
                    const FmDiag* x = (const FmDiag*)fmbLastWarnings->items[w];
                    gxAddDiag(c, r, "warning", x->line, x->col, x->message);
                    if (x->code) ((GxDiag*)r->diags->items[r->diags->count - 1])->code = fcFmt(c, "E%d", x->code);
                }
            }
        } FC_CATCH(c) {
            int i;
            if (c->err.kind != FC_ERR_MARKUP) { fcU16Free(&u); fcRethrow(c); }
            for (i = 0; c->err.list && i < c->err.list->count; i++) { const FmDiag* x = (const FmDiag*)c->err.list->items[i]; gxAddDiag(c, r, x->warning ? "warning" : "error", x->line, x->col, x->message); if (x->code) ((GxDiag*)r->diags->items[r->diags->count - 1])->code = fcFmt(c, "E%d", x->code); }
        } FC_END_TRY;
        fcU16Free(&u);
        if (script) { FcBuf b = {0}; fcBufStr(&b, ""); fcOut8(&b, script); r->data = (uint8_t*)fcStrN(c, b.p, b.len); r->n = b.len; r->ok = true; fcBufFree(&b); }
        r->log = "";
        return;
    }
    if (mdIsModelSource(path)) {
        const char* message;
        size_t m = 0;
        /* (the text given - an editor's unsaved one -, not the file on the disk) */
        const uint8_t* data = mdConvertBytes(c, path, bytes, n, MD_FPS, &m, &message);
        r->generator = "model";
        r->resource = true;
        r->log = "";
        if (!data) { gxAddDiag(c, r, "error", 0, 0, message ? message : "the model cannot be converted"); return; }
        r->data = (uint8_t*)data; r->n = m; r->ok = true;
        return;
    }
    if ((d = gxFind(path, false)) == NULL && (d = gxFind(path, true)) == NULL) {
        r->generator = NULL;
        gxAddDiag(c, r, "error", 0, 0, fcFmt(c, "no generator takes '%s' (forge generators: the table)", fcBaseName(path)));
        return;
    }
    gxLock();
    gxExecute(c, d, path, bytes, n, r);
    gxUnlock();
}
static void gxResultJson(FcCtx* c, FcBuf* b, const char* path, const GxResult* r, bool text) {
    int i;
    fcBufStr(b, "{\"path\":");
    fjEscape(b, pjFull(c, path, "."), true);
    fcBufStr(b, ",\"generator\":");
    if (r->generator) fjEscape(b, r->generator, true); else fcBufStr(b, "null");
    fcBufFmt(b, ",\"output\":\"%s\",\"ok\":%s,\"cached\":%s", text ? "source" : "resource", r->ok ? "true" : "false", r->cached ? "true" : "false");
    if (r->ok && text) { fcBufStr(b, ",\"text\":"); fjEscape(b, fcStrN(c, (const char*)r->data, r->n), true); }
    else if (r->ok) { fcBufStr(b, ",\"base64\":\""); fcBufStr(b, gxB64(c, r->data, r->n)); fcBufChar(b, '"'); }
    fcBufStr(b, ",\"items\":[");
    for (i = 0; i < r->diags->count; i++) {
        const GxDiag* d = (const GxDiag*)r->diags->items[i];
        if (i) fcBufChar(b, ',');
        fcBufFmt(b, "{\"line\":%d,\"column\":%d,\"severity\":\"%s\",\"code\":\"%s\",\"message\":", d->line, d->column, d->severity, d->code ? d->code : "GEN");
        fjEscape(b, d->message, true);
        fcBufStr(b, ",\"file\":");
        fjEscape(b, pjFull(c, path, "."), true);
        fcBufChar(b, '}');
    }
    fcBufStr(b, "],\"log\":");
    fjEscape(b, r->log ? r->log : "", true);
    fcBufChar(b, '}');
}
/* the libraries of the project a file belongs to are loaded (their generators known): the nearest project file, or --project */
static void gxLoadProjectOf(FcCtx* c, const char* path, const char* project) {
    const char* p = project ? project : gxProjectFileOf(c, path);
    if (!p) return;
    FC_TRY(c) {
        pjWorkspaceOpen(c, p);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
    } FC_END_TRY;
}
/* serve's `generate`: the generators of the project of the file (the nearest project file, or `project`) are known, as `forge generate` knows them
 * (gxLoadProjectOf) - a client that only opened a file of a project, without a `project` message, gets what its library generates. Once per project
 * file (serve's main thread only; a `project` message registers its libraries again) */
static FcList* gxKnownProjects;
static void gxKnowProjectOf(const char* path, const char* project) {
    FcCtx t;
    int i;
    fcCtxInit(&t);
    FC_TRY(&t) {
        const char* p = project ? pjFull(&t, project, ".") : gxProjectFileOf(&t, path);
        bool seen = false;
        if (p && !gxOff()) {
            gxInit();
            gxLock();
            if (!gxKnownProjects) gxKnownProjects = fcListNew(&gxArena);
            for (i = 0; i < gxKnownProjects->count && !seen; i++) seen = strcmp((const char*)gxKnownProjects->items[i], p) == 0;
            if (!seen) fcListAdd(&gxArena, gxKnownProjects, (void*)fcStr(&gxArena, p));
            gxUnlock();
            if (!seen) gxLoadProjectOf(&t, path, p);
        }
    } FC_CATCH(&t) {
    } FC_END_TRY;
    fcCtxFree(&t);
}
static int gxGenerateMain(int argc, char** argv, const char* prelude, const char* store) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    const char* file = NULL;
    const char* overlay = NULL;
    const char* project = NULL;
    const char* output = NULL;
    bool json = false;
    int i, result;
    uint8_t* bytes;
    size_t n = 0;
    GxResult r;
    bool text;
    for (i = 2; i < argc; i++) {
        if (streq0(argv[i], "--json")) json = true;
        else if (streq0(argv[i], "--overlay") && i + 1 < argc) overlay = argv[++i];
        else if (streq0(argv[i], "--project") && i + 1 < argc) project = argv[++i];
        else if (streq0(argv[i], "-o") && i + 1 < argc) output = argv[++i];
        else if (argv[i][0] == '-') { fprintf(stderr, "forge generate: unknown option '%s'\n", argv[i]); return 2; }
        else file = argv[i];
    }
    if (!file) { fprintf(stderr, "usage: forge generate <file> [--overlay [<file>=]<text>] [--project <file.fireproj>] [-o <out>] [--json]\n"); return 2; }
    gxSetFolders(prelude, store);
    fcCtxInit(c);
    if (overlay && strchr(overlay, '=') && !nbFileExists(overlay)) {
        const char* eq = strchr(overlay, '=');
        const char* src = fcStrN(c, overlay, (size_t)(eq - overlay));
        if (!streq0(pjFull(c, src, "."), pjFull(c, file, "."))) { fprintf(stderr, "forge generate: --overlay %s is not for %s\n", src, file); fcCtxFree(c); return 2; }
        overlay = eq + 1;
    }
    bytes = fbReadFile(overlay ? overlay : file, &n);
    if (!bytes) { fprintf(stderr, "The file '%s' does not exist or cannot be read.\n", fcFullPath(c, ".", overlay ? overlay : file)); fcCtxFree(c); return 1; }
    file = pjFull(c, file, ".");
    /* a markup file without --project belongs to the nearest project above it (the project of its folder or of a folder above); `forge ui` stays explicit */
    if (!project && fmIsUiMarkup(file)) project = gxProjectFileOf(c, file);
    gxLoadProjectOf(c, file, project);
    {
        FcList *held, *old, *sources = fmIsUiMarkup(file) ? gxMarkupEnter(c, project ? pjFull(c, project, ".") : NULL, &held, &old) : NULL;
        if (!sources) { held = fcListNew(c); old = NULL; }
        gxGenerateAny(c, file, bytes, n, &r);
        gxMarkupLeave(sources, held, old);
    }
    free(bytes);
    text = !r.resource;
    result = r.ok ? 0 : 1;
    if (json) {
        FcBuf b = {0};
        fcBufStr(&b, "");
        gxResultJson(c, &b, file, &r, text);
        fcBufChar(&b, '\n');
        fwrite(b.p, 1, b.len, stdout);
        fcBufFree(&b);
    } else {
        for (i = 0; i < r.diags->count; i++) {
            const GxDiag* d = (const GxDiag*)r.diags->items[i];
            if (d->line > 0 && d->column > 0) fprintf(stderr, "%s(%d,%d): %s %s: %s\n", file, d->line, d->column, d->severity, d->code ? d->code : "GEN", d->message);
            else if (d->line > 0) fprintf(stderr, "%s(%d): %s %s: %s\n", file, d->line, d->severity, d->code ? d->code : "GEN", d->message);
            else fprintf(stderr, "%s: %s GEN: %s\n", file, d->severity, d->message);
        }
        if (r.ok) {
            if (output) {
                if (!nbWriteBytes(c, output, r.data, r.n)) { fprintf(stderr, "forge generate: cannot write %s\n", output); result = 1; }
                else printf("%s (%zu bytes)\n", fcFullPath(c, ".", output), r.n);
            } else fwrite(r.data, 1, r.n, stdout);
        }
    }
    fcCtxFree(c);
    return result;
}
/* `forge generators [<project|solution>] [--json]`: the table (the built-in generators, the installed packages', those of the libraries of the workspace) */
static int gxGeneratorsMain(int argc, char** argv, const char* prelude, const char* store) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    bool json = false;
    const char* file = NULL;
    PkW w;
    int i;
    for (i = 2; i < argc; i++) { if (streq0(argv[i], "--json")) json = true; else if (argv[i][0] != '-') file = argv[i]; }
    gxSetFolders(prelude, store);
    fcCtxInit(c);
    if (file) {
        FC_TRY(c) {
            pjWorkspaceOpen(c, file);
        } FC_CATCH(c) {
            if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
            fprintf(stderr, "%s\n", c->err.message);
            fcCtxFree(c);
            return 1;
        } FC_END_TRY;
    }
    memset(&w, 0, sizeof w);
    fcBufStr(&w.b, "");
    gxWriteTable(c, &w, NULL, NULL);
    if (json) { fwrite(w.b.p, 1, w.b.len, stdout); putchar('\n'); }
    else {
        /* one line each: the patterns, what it makes, the class and where it comes from */
        FjError error;
        const FjValue* t = fjParse(c, fcStr(c, w.b.p), &error, NULL);
        for (i = 0; t && i < t->items->count; i++) {
            const FjValue* e = (const FjValue*)t->items->items[i];
            const FjValue* files = gxProp(e, "files");
            FcList* f = fcListNew(c);
            int k;
            for (k = 0; files && k < files->items->count; k++) fcListAdd(c, f, (void*)((const FjValue*)files->items->items[k])->text);
            if (gxStr(e, "builtin")) printf("%-28s %-8s built in (%s)\n", fgJoin(c, f, " "), gxStr(e, "output"), gxStr(e, "title"));
            else printf("%-28s %-8s %s of %s%s\n", fgJoin(c, f, " "), gxStr(e, "output"), gxStr(e, "class"), gxStr(e, "package"), gxStr(e, "projectFile") ? " (project)" : "");
        }
    }
    fcBufFree(&w.b);
    fcCtxFree(c);
    return 0;
}
