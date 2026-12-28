/* native/forge/build/linkage.c - linkage "static" and "shared" of a native build: the choice of the linkage
 * (shared where gcc/clang can, else static; static with `files`: nbWriteStaticFiles), nbBuildStatic (every library module a static or shared library in the
 * user-wide cache, built once for its content and the switches of the program; the program's own C compiled and linked with them), nbLinkDlls (Windows),
 * nbWriteStaticFiles; and the dry run of `forge-c buildplan static|shared`. The libraries that are not in the cache and the
 * program's C are compiled side by side (nbBuildJobs at a time, the costly ones first), then the program is linked; the log has each
 * library's lines together in the order of the plan. `--quick` builds the program and the libraries with its level (their own keys in the cache). */

static NbResult nbBuild(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output);
static NbResult nbBuildPluginC(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output);   /* (build/plugin.c) */

/* QuickNotApplied: a quick build (`--quick`) with linkage plugin builds as without it - the log says so (static and shared: nbBuildStatic builds it quick) */
static NbResult nbQuickNotApplied(FcCtx* c, const NbConfig* config, NbResult r) {
    if (config->quick >= 0) r.log = fcFmt(c, "%s: only with linkage \"source\" - linkage \"%s\" builds as without it.\n%s", nbQuickLabel(c, config->quick, NULL), config->linkage, r.log);
    return r;
}
/* the build with another linkage (AsSource and the fallback of "shared") */
static NbResult nbBuildAs(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output, const char* linkage, const char* why) {
    const char* before = config->linkage;
    NbResult r;
    config->linkage = linkage;
    r = nbBuild(c, b, config, target, toolchain, output);
    config->linkage = before;
    if (why) r.log = fcFmt(c, "%s\n%s", why, r.log);
    return r;
}
static bool nbIsHostTarget(const FgTarget* target) { return streq0(target->name, fgHostTarget()->name); }
/* a dry run: the line of the fallback of "shared" before the log of the plan (NULL: none) */
static const char* nbLinkageNote;

static NbResult nbBuildStatic(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output, bool shared);
static NbResult nbWriteStaticFiles(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output);
/* A plugin needs gcc or clang (MinGW on Windows). When the machine chose another compiler for building (TinyCC is the first of its order) and nobody named
 * one, gcc or clang of this machine builds the plugin; NULL: the toolchain stays (it can, it was asked for, or there is no other). */
static NbToolchain* nbPluginFallback(FcCtx* c, const NbToolchain* t, const FgTarget* target) {
    static const char* const kinds[] = { "gcc", "clang" };
    const char* k = nbKind(t);
    NbMachine m;
    int i;
    if (streq0(k, "gcc") || streq0(k, "clang") || !t->machineChoice || streq0(k, "files") || streq0(k, "custom")) return NULL;
    m = nbMachineLoad(c, NULL);
    for (i = 0; i < 2; i++) if (nbAllowsToolchain(target, kinds[i]) && nbMachineFound(c, &m, kinds[i])) return nbMark(c, nbMachineDefFor(c, &m, kinds[i]));
    return NULL;
}
/* The part of Build that chooses by the linkage (after WithDirection); handled: true and the result in *r - false: linkage "source" */
static bool nbBuildLinkage(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output, NbResult* r) {
    const char* kind = nbKind(toolchain);
    bool filesOrCustom = streq0(kind, "files") || streq0(kind, "custom");
    if (!config->linkage) return false;
    /* linkage "shared" (ROADMAP 9, phase C): Linux and macOS with gcc or clang, Windows with MinGW; elsewhere it is "static" and the log says so */
    if (fcAsciiIEq(config->linkage, "shared") && !filesOrCustom) {
        bool can = (streq0(kind, "gcc") || streq0(kind, "clang")) && ((streq0(target->platform, "posix") && nbIsHostTarget(target)) || streq0(target->platform, "windows"));
        if (can) { *r = nbBuildStatic(c, b, config, target, toolchain, output, true); return true; }
        if (b->dryRun) nbLinkageNote = fcFmt(c, "Linkage \"shared\" is only available on Linux and macOS with gcc or clang and on Windows with MinGW (not for the target '%s' with '%s'): built with linkage \"static\".", target->name, kind);
        *r = nbBuildAs(c, b, config, target, toolchain, output, "static", NULL);
        nbLinkageNote = NULL;
        r->log = fcFmt(c, "Linkage \"shared\" is only available on Linux and macOS with gcc or clang and on Windows with MinGW (not for the target '%s' with '%s'): built with linkage \"static\".\n%s",
            target->name, kind, r->log);
        return true;
    }
    if (fcAsciiIEq(config->linkage, "plugin")) {
        NbToolchain* other = nbPluginFallback(c, toolchain, target);
        *r = nbQuickNotApplied(c, config, nbBuildPluginC(c, b, config, target, other ? other : toolchain, output));
        if (other) r->log = fcFmt(c, "%s builds no plugins: built with %s instead.\n%s", streq0(kind, "tcc") ? "TinyCC" : kind, nbKind(other), r->log ? r->log : "");
        return true;
    }
    if (fcAsciiIEq(config->linkage, "static") && !filesOrCustom) { *r = nbBuildStatic(c, b, config, target, toolchain, output, false); return true; }
    if (fcAsciiIEq(config->linkage, "static") && streq0(kind, "files")) { *r = nbWriteStaticFiles(c, b, config, target, toolchain, output); return true; }
    return false;
}

/* the link of a build (with the symbol of the toolchain for `#if`) */
static FcLinked* nbLinkFor(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, const char* kind, FcNatives** registry, FgOptions* o) {
    memset(o, 0, sizeof *o);
    o->target = target;
    o->mode = b->mode;
    o->intWidth = b->intWidth;
    o->floatWidth = b->floatWidth;
    o->stripping = nbStrippingOf(config);
    o->optimize = nbOptimizeOf(config, target);
    o->globalJobs = config->globalJobs ? nbGlobalJobsParse(c, config->globalJobs) + 1 : 0;
    o->openWorld = config->linkage && (fcAsciiIEq(config->linkage, "shared") || fcAsciiIEq(config->linkage, "plugin"));
    return b->link ? b->link(c, b, o, registry, kind) : fgLinkNativeKind(c, b->path, b->prelude, b->storeRoot, b->strict, o, registry, kind);
}

/* The split mode of the program of linkage static/shared (fgSplitModeOf): as linkage "source" - `--quick` splits, else the configuration's (auto: by the size) */
static int nbStaticSplitMode(const NbConfig* config, const NbToolchain* t, bool shared) { const char* kind = nbKind(t); return fgSplitModeOf(nbQuickSplitOf(config, kind), config->stats && !shared, kind); }
/* GenerateStatic into the cache of the build (a dry run: a cache of its own, the generator named "cgen"); NULL: not possible (why) */
static FgStaticPlan* nbGenerateStatic(FcCtx* c, FcLinked* linked, FcNatives* registry, const FgTarget* target, NbToolchain* toolchain, NbConfig* config, FcStore* store, const char* cacheRoot,
    bool shared, const char** why) {
    FgStaticPlan* volatile plan = NULL;
    *why = NULL;
    FC_TRY(c) {
        plan = GenerateStatic(c, linked, registry->names, target, nbToolchainStamp(c, toolchain), nbStrippingOf(config), cacheRoot, shared, config->stats && !shared,
            nbStaticSplitMode(config, toolchain, shared), store);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_NATIVE) fcRethrow(c);
        *why = fcFmt(c, "Linkage \"%s\" is not possible for this program (%s): built with linkage \"source\".", shared ? "shared" : "static", c->err.message);
    } FC_END_TRY;
    return plan;
}

/* Linkage "shared" on Windows: links the DLLs that are not in the cache from their object files, in the order of the plan. NULL: done, else the failure. */
static const char* nbLinkDlls(FcCtx* c, const NbToolchain* toolchain, const FgTarget* target, FcList* all, FcList* missing, FcList* objects, FcList* unitObjects, const char* programFile,
    const char* workDir, FcBuf* log, int* step, int steps) {
    const char* found = nbFindC(c, toolchain);
    const char* cc = found ? found : nbEffectiveCCompiler(c, toolchain);
    FcList* libs = fcListNew(c);
    FcList* before = fcListNew(c);
    FILE* f;
    int i, k;
    if (toolchain->libs) for (i = 0; i < toolchain->libs->count; i++) fcListAdd(c, libs, toolchain->libs->items[i]);
    for (i = 0; i < target->linkLibCount; i++) fcListAdd(c, libs, (void*)target->linkLibs[i]);
    if ((f = fopen(programFile, "rb")) != NULL) {
        char line[4096];
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, "// fire-link: ", 14) == 0) {
                const char* flag = fcFmt(c, "-l%s", fgTrim(c, line + 14));
                if (!fcListHasStr(libs, flag)) fcListAdd(c, libs, (void*)flag);
            }
        }
        fclose(f);
    }
    for (i = 0; i < all->count; i++) {
        FgStaticLibrary* library = (FgStaticLibrary*)all->items[i];
        const char* file = fgLibraryFile(c, library, ".dll");
        int at = -1;
        for (k = 0; k < missing->count; k++) if (missing->items[k] == library) at = k;
        if (at >= 0) {
            const char* tempDir = nbCombine(c, library->directory, nbGuid(c));
            const char* temp = nbCombine(c, tempDir, fcBaseName(file));
            long long dllWatch = nbNowMs();
            FcBuf args = {0};
            NbRunResult run;
            nbBuilding(4, ++*step, steps, library->module, 0, 0);
            nbMkdirs(c, tempDir);
            fcBufFmt(&args, "-shared -static-libgcc -o \"%s\" \"%s\"", temp, (const char*)objects->items[at]);
            for (k = 0; k < ((FcList*)unitObjects->items[at])->count; k++) fcBufFmt(&args, " \"%s\"", (const char*)((FcList*)unitObjects->items[at])->items[k]);   /* (its units, `native.units`) */
            for (k = 0; k < before->count; k++) fcBufFmt(&args, " \"%s\"", (const char*)before->items[k]);
            fcBufStr(&args, " -Wl,--export-all-symbols");
            if (library->hidden && library->hidden->count > 0) {
                /* (in units: what only its units share is no export, as a `static` of the one file is none - else tens of thousands of names, of 65 535 a DLL can have.
                 * The linker reads the names from a file, a path relative to its folder: `-Wl,` cuts at commas) */
                const char* names = fcFmt(c, "%s.hidden", library->libraryName);
                nbWriteText(c, nbCombine(c, workDir, names), fcFmt(c, "--exclude-symbols=%s\n", fgJoin(c, library->hidden, ",")));
                fcBufFmt(&args, " -Wl,@%s", names);
            }
            fcBufFmt(&args, " -s %s", fgJoin(c, libs, " "));
            nbLogCommand(log, cc, args.p);
            run = nbRun(cc, args.p, workDir);
            nbTimeLine("module %s link: %lld ms (cpu %lld ms)", library->module, run.ms, run.cpuMs);
            nbAppendRun(log, &run);
            if (!run.ok || !nbFileExists(temp)) { nbDeleteTree(c, tempDir); fcBufFree(&args); return fcFmt(c, "The DLL of the module '%s' could not be linked (see the build log).", library->module); }
            rename(temp, file);
            nbDeleteTree(c, tempDir);
            CommitStatic(library);
            if (!nbBrief) fcBufFmt(log, "module %s: built in %lld ms -> %s\n", library->module, nbNowMs() - dllWatch, file);
            fcBufFree(&args);
        }
        fcListAdd(c, before, (void*)file);
    }
    return NULL;
}

/* the object of a library and those of its units for nbArchiveCommand, which puts its argument in quotes: `a.o" "u.o` */
static const char* nbObjectsArg(FcCtx* c, const char* obj, const FcList* more) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, obj);
    for (i = 0; more && i < more->count; i++) fcBufFmt(&b, "\" \"%s", (const char*)more->items[i]);
    return fcBufDone(c, &b);
}

/* ---- the compilers side by side: chains of commands (a library's units, its C and its link; the program's C), BuildJobs at a time, the costly ones first ---- */
/* A chain: its commands one after the other (the first that fails ends it); its log (malloc'd), whether it went through, the command that failed and its time. */
typedef struct NbChain { FcList* commands; long long cost; FcBuf log; bool ok; int failedAt; long long ms, cpuMs; const char* label; int cached; const char* name; int parts; } NbChain;   /* (name, parts: of the status - the module, in how many units) */   /* (cached: its commands the object cache answered) */   /* (label: what FIRE_BUILD_TIMES calls it) */
typedef struct NbChainJobs { NbChain** chains; int count, next; const char* workDir; int phase, *step, steps; pthread_mutex_t lock; } NbChainJobs;
static NbChain* nbChainNew(FcCtx* c, long long cost) { NbChain* ch = (NbChain*)fcAlloc(c, sizeof *ch); ch->commands = fcListNew(c); ch->cost = cost; ch->failedAt = -1; return ch; }
static long long nbSizeOf(const char* path) { struct stat st; return path && stat(path, &st) == 0 ? (long long)st.st_size : 0; }
static void* nbChainWorker(void* arg) {
    NbChainJobs* j = (NbChainJobs*)arg;
    for (;;) {
        NbChain* ch;
        long long start;
        int i, k;
        pthread_mutex_lock(&j->lock);
        i = j->next++;
        if (i < j->count) {
            /* (the parts of a module in the order they start: the costly ones first) */
            const NbChain* one = j->chains[i];
            int part = 1;
            for (k = 0; one->parts > 1 && k < i; k++) if (j->chains[k]->parts > 1 && streq0(j->chains[k]->name, one->name)) part++;
            nbBuilding(j->phase, ++*j->step, j->steps, one->name ? one->name : "?", part, one->parts);
        }
        pthread_mutex_unlock(&j->lock);
        if (i >= j->count) return NULL;
        ch = j->chains[i];
        start = nbNowMs();
        ch->ok = true;
        fcBufStr(&ch->log, "");
        for (k = 0; k < ch->commands->count; k++) {
            NbCommand* cmd = (NbCommand*)ch->commands->items[k];
            NbRunResult run;
            nbLogCommand(&ch->log, cmd->exe, cmd->args);
            run = nbRunCached(cmd, j->workDir);
            if (run.cached) ch->cached++;
            if (run.cpuMs > 0) ch->cpuMs += run.cpuMs;
            nbAppendRun(&ch->log, &run);
            if (!run.ok) { ch->ok = false; ch->failedAt = k; break; }
        }
        ch->ms = nbNowMs() - start;
    }
}
static int nbCmpChainCost(const void* a, const void* b) {
    const NbChain* x = *(const NbChain* const*)a;
    const NbChain* y = *(const NbChain* const*)b;
    return x->cost == y->cost ? 0 : x->cost > y->cost ? -1 : 1;
}
/* Runs the chains side by side (BuildJobs at a time - FIRE_BUILD_JOBS, else the cores -, the costly ones first); each keeps its log for the caller, who
 * puts the logs in the order of the plan. The status (nbBuilding) counts them on from *step, of `steps` of the build. */
static void nbRunChains(FcCtx* c, FcList* chains, const char* workDir, int phase, int* step, int steps) {
    NbChainJobs j;
    FcList* byCost = fcListCopy(c, chains);
    int jobs = nbBuildJobs(), threads, i;
    pthread_t* ts;
    if (chains->count == 0) return;
    nbStableSort(byCost, nbCmpChainCost);
    memset(&j, 0, sizeof j);
    j.chains = (NbChain**)byCost->items;
    j.count = byCost->count;
    j.workDir = workDir;
    j.phase = phase; j.step = step; j.steps = steps;
    pthread_mutex_init(&j.lock, NULL);
    threads = jobs < chains->count ? jobs : chains->count;
    ts = (pthread_t*)calloc((size_t)threads + 1, sizeof(pthread_t));
    if (!ts) fbOutOfMemory();
    fcMonitorThreads = true;
    for (i = 0; i < threads; i++) pthread_create(&ts[i], NULL, nbChainWorker, &j);
    for (i = 0; i < threads; i++) pthread_join(ts[i], NULL);
    fcMonitorThreads = false;
    pthread_mutex_destroy(&j.lock);
    free(ts);
    if (nbTimes()) {
        long long cpu = 0, longest = 0;
        int fromCache = 0;
        const char* longestName = "";
        for (i = 0; i < chains->count; i++) {
            NbChain* ch = (NbChain*)chains->items[i];
            if (ch->cached > 0 && ch->cached == ch->commands->count) { nbTimeLine("%s: from the object cache", ch->label ? ch->label : "?"); fromCache++; continue; }
            nbTimeLine("%s: %lld ms (cpu %lld ms)", ch->label ? ch->label : "?", ch->ms, ch->cpuMs);
            cpu += ch->cpuMs;
            if (ch->ms > longest) { longest = ch->ms; longestName = ch->label ? ch->label : "?"; }
        }
        nbTimeLine("side by side: %d (%d from the object cache), cpu %lld ms, longest %lld ms (%s), %d at a time", chains->count, fromCache, cpu, longest, longestName, threads);
    }
}
/* the log of a chain into the log of the build (its buffer goes) */
static void nbChainLogTo(NbChain* ch, FcBuf* log) { if (ch->log.p) fcBufPut(log, ch->log.p, ch->log.len); fcBufFree(&ch->log); }
static void nbChainsFree(FcList* chains) { int i; for (i = 0; i < chains->count; i++) fcBufFree(&((NbChain*)chains->items[i])->log); }

/* The quick build of linkage static/shared (`--quick`): the program and the library modules with the level of the quick build (their own keys in the cache -
 * the toolchain's stamp has the optimisation); the units of the packages (`native.units`) keep the toolchain's optimisation. */
static const char* nbQuickModulesLogLine(FcCtx* c, int level, const char* kind) {
    if (!nbQuickFlag(kind, level))
        return fcFmt(c, "%s: the toolchain '%s' keeps its optimisation (only gcc, clang, Emscripten and msvc build quicker).", nbQuickLabel(c, level, kind), kind);
    return fcFmt(c, "%s: a test build, not a release - the program and its library modules with %s (in the cache apart from those of a release); the units of the packages keep their optimisation.",
        nbQuickLabel(c, level, kind), nbQuickFlag(kind, level));
}

/* the commands of a library that is not in the cache (the dry run prints them), the library modules and the program's C compiled side by side, then the link */
static NbResult nbBuildStatic(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output, bool shared) {
    NbResult r = { false, output, "", NULL };
    const char* kind = nbKind(toolchain);
    FgOptions o;
    FcNatives* registry;
    FcLinked* linked;
    FcStore store;
    FcDict* instImports = fcDictNew(c, FC_KEY_PTR);
    FgStaticPlan* plan;
    const char* why;
    const char* cacheRoot;
    int step = 0, steps = 1;   /* (the status: nbBuilding) */
    int jobs;
    FcBuf log = {0};
    NbToolchain* cppToolchain;
    const char* configDirectory = config->path ? fcDirectoryName(c, config->path) : NULL;
    const char* workDir;
    const char* cFile;
    const char* nativesFile;
    const char* exe = fcFullPath(c, ".", output);
    bool dll = shared && streq0(target->platform, "windows");
    const char* ext;
    FcList* missing;
    FcList* unitObjects;          /* per library of `missing`: the objects of its units (`native.units`) */
    FcList* libChains;            /* per library of `missing`: its chain */
    FcList* libUnits;             /* per library of `missing`: its units (NbPkgUnit*) */
    FcList* libTemps;             /* per library of `missing`: the temporary library its chain makes (NULL: a DLL, linked later) */
    FcList* libSplitChains;       /* per library of `missing`: a library in units (shared) - the chains of its units (NULL: none) */
    FcList* libLinks;             /* per library of `missing`: a library in units - the chain that links it after its units (NULL: none) */
    FcList* pkgUnitChains;        /* the units of packages that are compiled with the program (NbChain*, with pkgUnitList) */
    FcList* pkgUnitList;
    FcList* chains;               /* all of them, for nbRunChains */
    FcList* programChains;        /* the program's C to its objects (each unit of a split program apart; the natives in C++ before the link) */
    FcList* programCommands;
    NbCommand* programLink;
    NbToolchain* programToolchain;
    NbToolchain* releaseToolchain = toolchain;   /* (the units of the packages: their optimisation also in a quick build) */
    FcList* objects;
    FcList* libraries;
    FcList* commands;
    const char* statsMap = NULL;
    const char* identity = fgGeneratorIdentity;
    const char* quickLine = NULL;
    const char* includes;         /* (the object cache: what the units include - nbIncludesHash) */
    NbResources resources;        /* the Win32 resources of a project (nbResourcesFor): compiled before the link, linked with the program */
    bool gui, linkedOk = true, built;
    long long watch = nbNowMs(), compileWatch;
    int i, k;
    if (!nbFind(c, toolchain)) return nbBuildAs(c, b, config, target, toolchain, output, "source", NULL);   /* (no compiler: the normal build offers one) */
    if (!b->dryRun) nbMkdirs(c, fcDirectoryName(c, exe));
    /* (a quick build: the toolchain with its level - before the keys of the libraries are made, they have the optimisation) */
    if (config->quick >= 0) {
        quickLine = nbQuickModulesLogLine(c, config->quick, kind);
        toolchain = nbQuickApply(c, toolchain, config->quick);
    }
    linked = nbLinkFor(c, b, config, target, kind, &registry, &o);
    nbTimeLine("frontend: %lld ms", nbNowMs() - watch);
    memset(&store, 0, sizeof store);
    store.root = b->storeRoot;
    if (b->overlay) b->overlay(c, b, &store);
    cacheRoot = b->dryRun ? fcFmt(c, "%sfire-plan-cache-%s", nbTempPath(c), nbGuid(c)) : nbNativeCacheRoot(c);
    if (b->dryRun) fgGeneratorIdentity = "cgen";
    nbExternResources(linked, nbKind(toolchain), target);
    FC_TRY(c) { plan = nbGenerateStatic(c, linked, registry, target, toolchain, config, &store, cacheRoot, shared, &why); }
    FC_CATCH(c) { fgGeneratorIdentity = identity; if (b->dryRun) nbDeleteTree(c, cacheRoot); fcRethrow(c); } FC_END_TRY;
    fgGeneratorIdentity = identity;
    if (!plan) { if (b->dryRun) nbDeleteTree(c, cacheRoot); return nbBuildAs(c, b, config, target, releaseToolchain, output, "source", why); }
    if (plan->natives && (cppToolchain = nbCppFallback(c, releaseToolchain)) != NULL) {
        NbResult inner;
        const char* note = nbCppFallbackNote(c, releaseToolchain, cppToolchain, plan->natives);
        if (b->dryRun) nbDeleteTree(c, cacheRoot);
        nbPlanNote = note;
        inner = nbBuild(c, b, config, target, cppToolchain, output);
        nbPlanNote = NULL;
        inner.log = fcFmt(c, "%s\n%s", note, inner.log);
        return inner;
    }
    fcBufStr(&log, "");
    if (quickLine) fcBufFmt(&log, "%s\n", quickLine);
    if (!nbBrief) fcOut8(&log, plan->log);
    if (!b->dryRun && !nbBrief) fcBufFmt(&log, "generated in %lld ms\n", nbNowMs() - watch);
    nbTimeLine("frontend and generator: %lld ms", nbNowMs() - watch);
    workDir = nbWorkDir(c, b, exe);
    cFile = nbWriteFiles(c, &store, instImports, workDir, plan->programC, target, "fire_program.c", configDirectory, plan->natives, plan->units);
    includes = b->dryRun ? NULL : nbIncludesHash(c, workDir);
    nativesFile = plan->natives ? nbCombine(c, workDir, "fire_natives.cpp") : NULL;
    gui = linked->asmInfo && linked->asmInfo->gui;
    ext = dll ? ".dll" : shared ? ".so" : streq0(kind, "msvc") ? ".lib" : ".a";
    missing = fcListNew(c);
    objects = fcListNew(c);
    for (i = 0; i < plan->libraries->count; i++) if (!((FgStaticLibrary*)plan->libraries->items[i])->cached) fcListAdd(c, missing, plan->libraries->items[i]);
    commands = fcListNew(c);
    unitObjects = fcListNew(c);
    libChains = fcListNew(c);
    libUnits = fcListNew(c);
    libTemps = fcListNew(c);
    libSplitChains = fcListNew(c);
    libLinks = fcListNew(c);
    pkgUnitChains = fcListNew(c);
    pkgUnitList = fcListNew(c);
    chains = fcListNew(c);
    programChains = fcListNew(c);
    programToolchain = toolchain;
    /* the libraries that are not in the cache: each its C (the generator wrote it there) to an object file, that into the library, then its interface */
    for (i = 0; i < missing->count; i++) {
        FgStaticLibrary* library = (FgStaticLibrary*)missing->items[i];
        const char* obj = nbCombine(c, workDir, fcFmt(c, "%s%s", library->libraryName, streq0(kind, "msvc") ? ".obj" : ".o"));
        const char* temp = nbCombine(c, library->directory, b->dryRun ? fcFmt(c, "TEMP%s", ext) : fcFmt(c, "%s%s", nbGuid(c), ext));
        /* (the units of the package of the module, `native.units`: compiled once - with the library, which the cache keeps - and put into it; the module's C gets
         * FIRE_PKG_UNITS_<IMPORT>, so the bridge calls them directly) */
        FcList* units = nbModuleUnits(c, &store, instImports, library->module);
        FcList* libUnitObjects = fcListNew(c);
        NbToolchain* lt = nbWithUnitDefines(c, programToolchain, units);
        NbChain* ch = nbChainNew(c, nbSizeOf(library->cFile));
        ch->name = library->module;
        ch->label = fcFmt(c, "module %s (%lld KB of C)", library->module, nbSizeOf(library->cFile) / 1024);
        fcListAdd(c, objects, (void*)obj);
        fcListAdd(c, unitObjects, libUnitObjects);
        fcListAdd(c, libChains, ch);
        fcListAdd(c, libUnits, units);
        fcListAdd(c, libTemps, dll ? NULL : (void*)temp);
        fcListAdd(c, libSplitChains, NULL);
        fcListAdd(c, libLinks, NULL);
        if (units->count > 0) {
            NbToolchain* ut = nbUnitToolchain(c, releaseToolchain, shared && !dll);
            if (nbIsWatcom(kind))
                fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "native-config: the package '%s' has a unit of its own (`native.units`), which the toolchain '%s' does not build.", ((NbPkgUnit*)units->items[0])->import, kind));
            for (k = 0; k < units->count; k++) {
                const NbPkgUnit* u = (const NbPkgUnit*)units->items[k];
                const char* file = nbCombine(c, workDir, fcFmt(c, "%s_%s", library->libraryName, u->name));
                const char* unitObj = nbChangeExtension(c, file, streq0(kind, "msvc") ? ".obj" : ".o");
                if (!nbCopyFile(c, u->file, file)) { r.error = fcFmt(c, "native-config: the unit '%s' of the package '%s' cannot be read.", u->file, u->import); goto failed; }
                fcListAdd(c, ch->commands, nbCompilerCommand(c, ut, target, file, workDir, unitObj, false, NULL, false, "c", true, NULL, NULL, NULL, false));
                fcListAdd(c, libUnitObjects, (void*)unitObj);
            }
        }
        if (dll && !library->units) {
            /* a DLL: here only its object file - it is linked below, after the DLLs it imports from */
            fcListAdd(c, ch->commands, nbCompilerCommand(c, lt, target, library->cFile, workDir, obj, false, NULL, false, "c", true, NULL, NULL, NULL, false));
        } else if (library->units) {
            /* a large library in units (GenerateStatic): each unit to an object side by side (shared: position-independent), then the library from them -
             * a shared library linked, a static one archived (a DLL: linked below, after the DLLs it imports from) */
            FcList* splitChains = fcListNew(c);
            FcList* objs = fcListNew(c);
            NbChain* linkChain = nbChainNew(c, 0);
            /* (a debug build says so in the header of the units: nbCompilerCommand reads it there; a .so: always optimised, as one file) */
            const char* header = shared && !dll ? NULL : nbCombine(c, nbDirName(c, library->cFile), "fire_program.h");
            linkChain->name = library->module;
            linkChain->label = fcFmt(c, "module %s %s", library->module, shared ? "link" : "archive");
            for (k = 0; k < library->units->count; k++) {
                const char* unit = (const char*)library->units->items[k];
                const char* unitObj = nbCombine(c, workDir, fcFmt(c, "%s_%s", library->libraryName, nbChangeExtension(c, fcBaseName(unit), streq0(kind, "msvc") ? ".obj" : ".o")));
                NbChain* uc = nbChainNew(c, nbSizeOf(unit));
                uc->name = library->module; uc->parts = library->units->count;
                uc->label = fcFmt(c, "module %s unit %s (%lld KB)", library->module, fcBaseName(unit), nbSizeOf(unit) / 1024);
                fcListAdd(c, uc->commands, nbUnitCommand(c, nbCompilerCommand(c, lt, target, unit, workDir, unitObj, shared && !dll, NULL, false, "c", true, NULL, header, NULL, !shared), kind));
                nbObjectKeyFor(c, lt, target, (NbCommand*)uc->commands->items[0], unit, unitObj, workDir, includes);
                ((NbCommand*)uc->commands->items[0])->objKept = NULL;   /* (of a package: only in the cache of the user) */
                fcListAdd(c, splitChains, uc);
                fcListAdd(c, objs, (void*)unitObj);
            }
            if (!dll) for (k = 0; k < libUnitObjects->count; k++) fcListAdd(c, objs, libUnitObjects->items[k]);
            if (dll) {
                objects->items[objects->count - 1] = objs->items[0];
                for (k = 1; k < objs->count; k++) fcListAdd(c, libUnitObjects, objs->items[k]);
                linkChain = NULL;
            } else if (shared) {
                const char* so = fgLibraryFile(c, library, ext);
                FcList* rest = fcListNew(c);
                NbCommand* link;
                NbCommand* k2 = (NbCommand*)fcAlloc(c, sizeof *k2);
                for (k = 1; k < objs->count; k++) fcListAdd(c, rest, objs->items[k]);
                link = nbCompilerCommand(c, lt, target, (const char*)objs->items[0], workDir, temp, true, NULL, false, "c", false, rest, library->cFile, NULL, false);
                k2->exe = link->exe; k2->args = fcFmt(c, "%s -Wl,-soname,%s -lm", link->args, fcBaseName(so));
                fcListAdd(c, linkChain->commands, k2);
            } else {
                FcList* rest = fcListNew(c);
                for (k = 1; k < objs->count; k++) fcListAdd(c, rest, objs->items[k]);
                fcListAdd(c, linkChain->commands, nbArchiveCommand(c, lt, temp, nbObjectsArg(c, (const char*)objs->items[0], rest)));
            }
            libSplitChains->items[libSplitChains->count - 1] = splitChains;
            libLinks->items[libLinks->count - 1] = linkChain;
        } else if (shared) {
            /* a shared library: position-independent, its own name inside; what it needs of the program the program exports (-rdynamic) */
            const char* so = fgLibraryFile(c, library, ext);
            NbCommand* link = nbCompilerCommand(c, lt, target, library->cFile, workDir, temp, true, NULL, false, "c", false, libUnitObjects->count > 0 ? libUnitObjects : NULL, NULL, NULL, false);
            NbCommand* k2 = (NbCommand*)fcAlloc(c, sizeof *k2);
            k2->exe = link->exe; k2->args = fcFmt(c, "%s -Wl,-soname,%s -lm", link->args, fcBaseName(so));
            fcListAdd(c, ch->commands, k2);
        } else {
            fcListAdd(c, ch->commands, nbCompilerCommand(c, lt, target, library->cFile, workDir, obj, false, NULL, false, "c", true, NULL, NULL, NULL, true));
            fcListAdd(c, ch->commands, nbArchiveCommand(c, lt, temp, nbObjectsArg(c, obj, libUnitObjects)));
        }
        {
            FcList* splitChains = (FcList*)libSplitChains->items[i];
            NbChain* linkChain = (NbChain*)libLinks->items[i];
            if (b->dryRun) {
                for (k = 0; k < ch->commands->count; k++) fcListAdd(c, commands, ch->commands->items[k]);
                for (k = 0; splitChains && k < splitChains->count; k++) fcListAdd(c, commands, ((NbChain*)splitChains->items[k])->commands->items[0]);
                if (linkChain) fcListAdd(c, commands, linkChain->commands->items[0]);
                continue;
            }
            if (ch->commands->count > 0) fcListAdd(c, chains, ch);
            else ch->ok = true;
            for (k = 0; splitChains && k < splitChains->count; k++) fcListAdd(c, chains, splitChains->items[k]);
        }
    }
    /* (a library before the ones it needs: the linker resolves in that order) */
    libraries = fcListNew(c);
    {
        /* (the units of a package whose natives are in the program's file - no module of its own: compiled with the program and linked into it, as with
         * linkage "source") */
        FcList* all = nbPackageUnits(c, &store, instImports, linked);
        NbToolchain* ut = NULL;
        for (i = 0; i < all->count; i++) {
            const NbPkgUnit* u = (const NbPkgUnit*)all->items[i];
            const char* key = fcFmt(c, "pkg:%s", fcAsciiLower(c, u->import));
            const char* file;
            const char* unitObj;
            NbChain* ch;
            bool inModule = false;
            for (k = 0; k < plan->libraries->count; k++) if (streq0(((FgStaticLibrary*)plan->libraries->items[k])->module, key)) inModule = true;
            if (inModule) continue;
            if (nbIsWatcom(kind))
                fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "native-config: the package '%s' has a unit of its own (`native.units`), which the toolchain '%s' does not build.", u->import, kind));
            if (!ut) ut = nbUnitToolchain(c, releaseToolchain, false);
            file = nbCombine(c, workDir, u->name);
            unitObj = nbChangeExtension(c, file, streq0(kind, "msvc") ? ".obj" : ".o");
            if (!nbCopyFile(c, u->file, file)) { r.error = fcFmt(c, "native-config: the unit '%s' of the package '%s' cannot be read.", u->file, u->import); goto failed; }
            ch = nbChainNew(c, nbSizeOf(file));
            ch->name = u->import;
            ch->label = fcFmt(c, "package unit %s", u->name);
            fcListAdd(c, ch->commands, nbCompilerCommand(c, ut, target, file, workDir, unitObj, false, NULL, gui, "c", true, NULL, NULL, NULL, false));
            fcListAdd(c, libraries, (void*)unitObj);
            if (b->dryRun) { fcListAdd(c, commands, ch->commands->items[0]); continue; }
            fcListAdd(c, pkgUnitChains, ch);
            fcListAdd(c, pkgUnitList, (void*)u);
            fcListAdd(c, chains, ch);
        }
    }
    for (i = plan->libraries->count - 1; i >= 0; i--) fcListAdd(c, libraries, (void*)fgLibraryFile(c, (FgStaticLibrary*)plan->libraries->items[i], ext));
    if (config->stats && !shared && nsMapOptions(c, kind, "x")) statsMap = nsMapFileOf(c, exe);
    resources = nbResourcesFor(c, b, releaseToolchain, target, workDir, linked->asmInfo);
    nbResourcesEmbed(c, &resources, linked, releaseToolchain, target, workDir);
    fcOut8(&log, fcBufDone(c, &resources.log));
    if (resources.error) { r.error = resources.error; goto failed; }
    if (b->dryRun) for (i = 0; i < resources.commands->count; i++) fcListAdd(c, commands, resources.commands->items[i]);
    {
        /* (the program gets the defines of the units its packages have, as with linkage "source"; its C compiled to an object of its own - side by side with
         * the libraries -, then linked with them: gcc and clang; a split program each unit apart, as with linkage "source" - in a quick build the natives of
         * the packages with the toolchain's optimisation) */
        FcList* pkgUnits = nbPackageUnits(c, &store, instImports, linked);
        NbToolchain* pt = nbWithUnitDefines(c, toolchain, pkgUnits);
        FcList* units = fcListNew(c);
        if (plan->units) {
            NbToolchain* nativesToolchain = config->quick >= 0 ? nbWithUnitDefines(c, releaseToolchain, pkgUnits) : NULL;
            for (i = 0; i < plan->units->count; i++) if (((FgSplitUnit*)plan->units->items[i])->kind != SUK_Header) fcListAdd(c, units, plan->units->items[i]);
            nbUnitOrderNatives = nativesToolchain != NULL;
            nbStableSort(units, nbUnitOrderCmp);
            programCommands = nbSplitCommands(c, pt, target, units, ((FgSplitUnit*)plan->units->items[0])->name, nativesFile, workDir, exe, gui, nativesToolchain, libraries);
        } else if (!nativesFile && (streq0(kind, "gcc") || streq0(kind, "clang"))) {
            const char* obj = nbCombine(c, workDir, "fire_program.o");
            programCommands = fcListNew(c);
            fcListAdd(c, programCommands, nbCompilerCommand(c, pt, target, cFile, workDir, obj, false, NULL, gui, "c", true, NULL, NULL, NULL, false));
            fcListAdd(c, programCommands, nbCompilerCommand(c, pt, target, obj, workDir, exe, false, NULL, gui, "c", false, libraries, cFile, NULL, false));
        } else programCommands = nbBuildCommands(c, pt, target, cFile, nativesFile, workDir, exe, gui, libraries);
        for (k = 0; k < programCommands->count; k++) {
            NbCommand* cmd = (NbCommand*)programCommands->items[k];
            NbCommand* k2 = (NbCommand*)fcAlloc(c, sizeof *k2);
            const char* args = cmd->args;
            /* (shared: the program exports what the libraries need of it, and finds them next to itself) */
            if (shared && !dll && k == programCommands->count - 1) args = fcFmt(c, "%s -rdynamic -Wl,-rpath,$ORIGIN", args);
            /* (`--stats`: the map of the program - the code of the library modules is counted by the library it comes from) */
            if (statsMap) args = k == programCommands->count - 1 ? fcFmt(c, "%s %s", args, nsMapOptions(c, kind, statsMap)) : fcFmt(c, "%s -ffunction-sections", args);
            /* (the Win32 resources of the project: with the link) */
            if (k == programCommands->count - 1) args = nbLinkArgsWithResources(c, kind, args, resources.objects);
            k2->exe = cmd->exe; k2->args = args;
            k2->source = cmd->source; k2->output = cmd->output;
            /* (a unit's object in the object cache - not with the map of --stats: other flags) */
            if (!statsMap) { k2->objKey = cmd->objKey; k2->objKept = cmd->objKept; k2->obj = cmd->obj; }
            programCommands->items[k] = k2;
            if (b->dryRun) fcListAdd(c, commands, k2);
        }
        programLink = (NbCommand*)programCommands->items[programCommands->count - 1];
        if (!b->dryRun && units->count > 0) {
            /* (each unit a chain of its own, by the size of its file - as the files of the libraries) */
            for (k = 0; k < units->count; k++) {
                NbChain* ch = nbChainNew(c, nbSizeOf(nbCombine(c, workDir, ((FgSplitUnit*)units->items[k])->name)));
                ch->name = nbStatusName(c, b, exe); ch->parts = units->count;
                ch->label = fcFmt(c, "program unit %s (%lld KB)", ((FgSplitUnit*)units->items[k])->name, ch->cost / 1024);
                fcListAdd(c, ch->commands, programCommands->items[k]);
                fcListAdd(c, programChains, ch);
                fcListAdd(c, chains, ch);
            }
            /* (the natives in C++: compiled with the link) */
        } else if (!b->dryRun && programCommands->count > 1) {
            NbChain* ch = nbChainNew(c, nbSizeOf(cFile));
            ch->name = nbStatusName(c, b, exe);
            ch->label = fcFmt(c, "program (%lld KB of C)", ch->cost / 1024);
            for (k = 0; k < programCommands->count - 1; k++) fcListAdd(c, ch->commands, programCommands->items[k]);
            fcListAdd(c, programChains, ch);
            fcListAdd(c, chains, ch);
        }
    }
    /* (the precompiled header of the runtime for the units of the program and of the libraries in units - build/pch.c) */
    if (b->dryRun) nbPchApply(c, config, kind, target, workDir, commands, true, false, commands, &log);
    else {
        FcList* all = fcListNew(c);
        for (i = 0; i < chains->count; i++) for (k = 0; k < ((NbChain*)chains->items[i])->commands->count; k++) fcListAdd(c, all, ((NbChain*)chains->items[i])->commands->items[k]);
        nbPchApply(c, config, kind, target, workDir, all, false, false, NULL, &log);
    }
    if (b->dryRun) {
        /* the text of `buildplan`: the commands, the files of the build, the C file of each library */
        FcBuf* p = b->plan;
        FcList* files = nbSortedFiles(c, workDir, true);
        const char* text = fcBufDone(c, &log);
        if (nbPlanNote) text = fcFmt(c, "%s\n%s", nbPlanNote, text);
        if (nbLinkageNote) text = fcFmt(c, "%s\n%s", nbLinkageNote, text);
        text = fgReplace(c, fgReplace(c, text, workDir, "<build>"), cacheRoot, "<cache>");
        fcBufFmt(p, "toolchain %s\n", kind);
        if (*text) { fcBufStr(p, "log\n"); fcOut8(p, text); }
        for (i = 0; i < commands->count; i++) {
            NbCommand* cmd = (NbCommand*)commands->items[i];
            fcBufFmt(p, "command %s %s\n", cmd->exe, fgReplace(c, fgReplace(c, fgReplace(c, fgReplace(c, cmd->args, exe, "<program>"), workDir, "<build>"), cacheRoot, "<cache>"), nbNativeCacheRoot(c), "<native-cache>"));
        }
        fcBufStr(p, "key none\n");
        for (i = 0; i < files->count; i++) {
            size_t n = 0;
            uint8_t* data = fbReadFile(nbCombine(c, workDir, (const char*)files->items[i]), &n);
            FcSha256 h;
            fcShaInit(&h);
            if (data) fcShaUpdate(&h, data, n);
            free(data);
            fcBufFmt(p, "file %s %s\n", (const char*)files->items[i], fcShaHex(c, &h));
        }
        for (i = 0; i < plan->libraries->count; i++) {
            const FgStaticLibrary* l = (const FgStaticLibrary*)plan->libraries->items[i];
            size_t n = 0;
            uint8_t* data = fbReadFile(l->cFile, &n);
            FcSha256 h;
            fcShaInit(&h);
            if (data) fcShaUpdate(&h, data, n);
            fcBufFmt(p, "library %s %s%s%s\n", l->module, l->libraryName, l->cached ? " cached " : " ", data ? fcShaHex(c, &h) : "-");
            free(data);
        }
        if (plan->host) { fcBufStr(p, "host\n"); fcOut8(p, fgHostInfoJson(c, plan->host)); fcBufChar(p, '\n'); }
        nbDeleteTree(c, workDir);
        nbDeleteTree(c, cacheRoot);
        r.ok = true; r.output = exe; r.log = "";
        return r;
    }
    /* ---- the libraries, the units and the program's C side by side; then, in the order of the plan, each library into the cache and the logs */
    compileWatch = nbNowMs();
    steps = chains->count + 1;
    for (i = 0; i < missing->count; i++) if (libLinks->items[i] || dll) steps++;
    jobs = nbBuildJobs();   /* (for the log: the free memory is another one afterwards) */
    nbRunChains(c, chains, workDir, 3, &step, steps);
    if (includes) nbObjectCacheTrim(c, target);
    if (chains->count > 0 && !nbBrief) fcBufFmt(&log, "compiled side by side in %lld ms (%d at a time)\n", nbNowMs() - compileWatch, jobs < chains->count ? jobs : chains->count);
    {
        /* (the libraries in units: linked when all their units are there - side by side too) */
        FcList* links = fcListNew(c);
        for (i = 0; i < missing->count; i++) {
            FcList* splitChains = (FcList*)libSplitChains->items[i];
            bool ok = ((NbChain*)libChains->items[i])->ok;
            if (!libLinks->items[i]) continue;
            for (k = 0; k < splitChains->count; k++) if (!((NbChain*)splitChains->items[k])->ok) ok = false;
            if (ok) fcListAdd(c, links, libLinks->items[i]);
        }
        nbRunChains(c, links, workDir, 4, &step, steps);
    }
    for (i = 0; i < missing->count; i++) {
        FgStaticLibrary* library = (FgStaticLibrary*)missing->items[i];
        NbChain* ch = (NbChain*)libChains->items[i];
        FcList* units = (FcList*)libUnits->items[i];
        const char* temp = (const char*)libTemps->items[i];
        const char* file = fgLibraryFile(c, library, ext);
        FcList* splitChains = (FcList*)libSplitChains->items[i];
        NbChain* linkChain = (NbChain*)libLinks->items[i];
        nbChainLogTo(ch, &log);
        if (splitChains) {
            /* (a library in units: its units, then its link - the longest unit and the link count) */
            bool unitsOk = true;
            long long longest = ch->ms;
            for (k = 0; k < splitChains->count; k++) {
                NbChain* uc = (NbChain*)splitChains->items[k];
                nbChainLogTo(uc, &log);
                if (!uc->ok) unitsOk = false;
                if (uc->ms > longest) longest = uc->ms;
            }
            if (ch->ok && unitsOk && linkChain) { nbChainLogTo(linkChain, &log); if (!linkChain->ok) unitsOk = false; }
            if (ch->ok && !unitsOk) {
                if (temp) remove(temp);
                r.error = fcFmt(c, "The C compiler reported errors in the library module '%s' (see the build log).", library->module);
                goto failedChains;
            }
            if (ch->ok) ch->ms = longest + (linkChain ? linkChain->ms : 0);
        }
        if (!ch->ok) {
            if (temp) remove(temp);
            if (ch->failedAt < units->count) {
                const NbPkgUnit* u = (const NbPkgUnit*)units->items[ch->failedAt];
                r.error = fcFmt(c, "The C compiler reported errors in the unit '%s' of the package '%s' (see the build log).", fgFileNameOf(c, u->file), u->import);
            } else if (!shared && !dll && ch->failedAt == ch->commands->count - 1)
                r.error = fcFmt(c, "The library of the module '%s' could not be made (see the build log).", library->module);
            else r.error = fcFmt(c, "The C compiler reported errors in the library module '%s' (see the build log).", library->module);
            goto failedChains;
        }
        if (dll) { if (!nbBrief) fcBufFmt(&log, "module %s: compiled in %lld ms\n", library->module, ch->ms); continue; }
        if (!temp || !nbFileExists(temp)) {
            if (temp) remove(temp);
            r.error = shared ? fcFmt(c, "The C compiler reported errors in the library module '%s' (see the build log).", library->module)
                : fcFmt(c, "The library of the module '%s' could not be made (see the build log).", library->module);
            goto failedChains;
        }
        rename(temp, file);
        CommitStatic(library);
        if (!nbBrief) fcBufFmt(&log, "module %s: built in %lld ms -> %s\n", library->module, ch->ms, file);
    }
    for (i = 0; i < pkgUnitChains->count; i++) {
        NbChain* ch = (NbChain*)pkgUnitChains->items[i];
        const NbPkgUnit* u = (const NbPkgUnit*)pkgUnitList->items[i];
        const char* unitObj = nbChangeExtension(c, nbCombine(c, workDir, u->name), streq0(kind, "msvc") ? ".obj" : ".o");
        nbChainLogTo(ch, &log);
        if (!ch->ok || !nbFileExists(unitObj)) { r.error = fcFmt(c, "The C compiler reported errors in the unit '%s' of the package '%s' (see the build log).", fgFileNameOf(c, u->file), u->import); goto failedChains; }
    }
    if (dll) {
        const char* failure = nbLinkDlls(c, toolchain, target, plan->libraries, missing, objects, unitObjects, cFile, workDir, &log, &step, steps);
        if (failure) { r.error = failure; goto failed; }
    }
    watch = nbNowMs();
    {
        long long longest = 0;
        for (i = 0; i < programChains->count; i++) {
            NbChain* ch = (NbChain*)programChains->items[i];
            nbChainLogTo(ch, &log);
            if (!ch->ok) linkedOk = false;
            if (ch->ms > longest) longest = ch->ms;
        }
        watch -= longest;   /* (the program's C was compiled side by side with the libraries: its longest part counts) */
    }
    if (linkedOk && !nbRunResources(c, &resources, workDir, &log)) { r.error = resources.error; goto failed; }
    if (linkedOk) {
        NbRunResult run;
        nbBuilding(4, steps, steps, nbStatusName(c, b, exe), 0, 0);
        nbLogCommand(&log, programLink->exe, programLink->args);
        run = nbRun(programLink->exe, programLink->args, workDir);
        nbTimeLine("link: %lld ms (cpu %lld ms)", run.ms, run.cpuMs);
        nbAppendRun(&log, &run);
        linkedOk = run.ok;
    }
    if (!nbBrief) fcBufFmt(&log, "program built in %lld ms\n", nbNowMs() - watch);
    built = linkedOk && nbFileExists(exe);
    if (built && !resources.project) nbApplyPeMetadata(c, exe, linked->asmInfo, target, resources.objects->count > resources.embedded, &log);
    if (built) nbDesktopEntry(c, b, exe, linked->asmInfo, target, &log);
    if (built && config->stats) {
        if (shared) fcBufStr(&log, "--stats: not with linkage \"shared\" (the libraries are not in the program) - use static or source.\n");
        else nbWriteStats(c, target, exe, workDir, cFile, statsMap, plan->funcs, &log);
    }
    if (built) { const char* after = nbAfterLink(c, toolchain, target, exe); if (after) fcBufFmt(&log, "%s\n", after); }
    /* (shared: the libraries next to the program - it finds them there, wherever the cache is) */
    if (built && shared) {
        for (i = 0; i < plan->libraries->count; i++) {
            const char* from = fgLibraryFile(c, (FgStaticLibrary*)plan->libraries->items[i], ext);
            const char* next = nbCombine(c, nbDirName(c, exe), fcBaseName(from));
            nbCopyFile(c, from, next);
            if (!nbBrief) fcBufFmt(&log, "%s next to the program\n", fcBaseName(next));
        }
        /* (what a plugin built for this program needs to know: `--linkage plugin --host <program>`) */
        if (plan->host) {
            const char* stem = fcBaseName(exe);
            const char* dot = strrchr(stem, '.');
            for (i = 0; i < plan->host->modules->count; i++) { FgPluginHostModule* m = (FgPluginHostModule*)plan->host->modules->items[i]; m->library = fcFmt(c, "%s%s", m->library, ext); }
            if (plan->host->runtime) plan->host->runtime = fcFmt(c, "%s%s", plan->host->runtime, ext);
            nbWriteText(c, nbCombine(c, nbDirName(c, exe), fcFmt(c, "%s.firehost", dot ? fcStrN(c, stem, (size_t)(dot - stem)) : stem)), fgHostInfoJson(c, plan->host));
        }
    }
    if (!b->keepSources) nbDeleteTree(c, workDir);
    r.ok = built;
    r.output = exe;
    r.log = fcBufDone(c, &log);
    if (!built) r.error = "The C++ compiler of the native build reported errors (see the build log).";
    return r;
failedChains:
    nbChainsFree(chains);
failed:
    if (!b->keepSources) nbDeleteTree(c, workDir);
    r.ok = false;
    r.output = exe;
    r.log = fcBufDone(c, &log);
    return r;
}

/* Linkage "static" with a toolchain that only writes files (an ESP-IDF component): the program's C and the C of every library module as translation units. */
static NbResult nbWriteStaticFiles(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output) {
    NbResult r = { false, output, "", NULL };
    FgOptions o;
    FcNatives* registry;
    FcLinked* linked = nbLinkFor(c, b, config, target, nbKind(toolchain), &registry, &o);
    FcStore store;
    FcDict* instImports = fcDictNew(c, FC_KEY_PTR);
    FgStaticPlan* plan;
    const char* why;
    const char* project = NULL;
    const char* directory = nbIsEsp8266Project(target, toolchain) ? nbEsp8266Component(c, output, &project) : fcFullPath(c, ".", output);
    const char* configDirectory = config->path ? fcDirectoryName(c, config->path) : NULL;
    FcList* files = fcListNew(c);
    FcList* existing;
    FcBuf log = {0};
    FcBuf srcs = {0};
    int i;
    memset(&store, 0, sizeof store);
    store.root = b->storeRoot;
    if (b->overlay) b->overlay(c, b, &store);
    {
        FgStaticPlan* volatile p = NULL;
        why = NULL;
        FC_TRY(c) { p = GenerateStatic(c, linked, registry->names, target, fcFmt(c, "files|%s", toolchain->layout ? toolchain->layout : ""), nbStrippingOf(config), nbNativeCacheRoot(c), false, false, -1, &store); }
        FC_CATCH(c) { if (c->err.kind != FC_ERR_NATIVE) fcRethrow(c); why = fcFmt(c, "Linkage \"static\" is not possible for this program (%s): written with linkage \"source\".", c->err.message); } FC_END_TRY;
        plan = p;
    }
    if (!plan) return nbBuildAs(c, b, config, target, toolchain, output, "source", why);
    nbWriteFiles(c, &store, instImports, directory, plan->programC, target, "fire_program.c", configDirectory, plan->natives, NULL);
    fcListAdd(c, files, (void*)"fire_program.c");
    if (plan->natives) fcListAdd(c, files, (void*)"fire_natives.cpp");
    for (i = 0; i < plan->libraries->count; i++) {
        FgStaticLibrary* library = (FgStaticLibrary*)plan->libraries->items[i];
        const char* name = fcFmt(c, "%s.c", library->libraryName);
        nbCopyFile(c, library->cFile, nbCombine(c, directory, name));
        CommitStatic(library);
        fcListAdd(c, files, (void*)name);
    }
    existing = nbSortedFiles(c, directory, false);
    for (i = 0; i < existing->count; i++) {
        const char* f = (const char*)existing->items[i];
        if (fcStartsWith(f, "fire_m") && fcEndsWith(f, ".c") && !strchr(f, '/') && !fcListHasStr(files, f)) remove(nbCombine(c, directory, f));
    }
    fcBufStr(&log, "");
    fcOut8(&log, plan->log);
    fcBufStr(&srcs, "");
    for (i = 0; i < files->count; i++) fcBufFmt(&srcs, "%s\"%s\"", i ? " " : "", (const char*)files->items[i]);
    if (toolchain->layout && streq0(toolchain->layout, "idf-component"))
        nbWriteText(c, nbCombine(c, directory, "CMakeLists.txt"), fcFmt(c,
            "# Generated by forge for target '%s' with linkage \"static\": the program and its library modules as an ESP-IDF component (call %s from the application).\n"
            "idf_component_register(SRCS %s\n                       INCLUDE_DIRS \".\")\n"
            "target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:C>:-std=gnu11> $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>)\n",
            target->name, target->entryName, fcBufDone(c, &srcs)));
    fcBufFmt(&log, "%s: %s, fire_rt.h and platform/%s/ for %s; the entry point is %s\n", directory, fgJoin(c, files, ", "), target->platform, target->name, target->entryName);
    if (project) nbWriteEsp8266Project(c, project, target, &log);
    if (toolchain->buildCommand && *fgTrim(c, toolchain->buildCommand)) {
        NbRunResult run = nbRunCommand(c, toolchain->buildCommand, project ? project : directory);
        r.ok = run.ok;
        nbAppendRun(&log, &run);
    } else r.ok = true;
    r.output = project ? project : directory;
    r.log = fcBufDone(c, &log);
    return r;
}
