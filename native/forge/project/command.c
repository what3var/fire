/* native/forge/project/command.c - the commands of projects and solutions: `forge-c build <project|solution>` (one project or `--all`: which engine, the build
 * of each in its order, the content copied next to the program, the packages of libraries), the check of a project (pjCheck) and what
 * `forge-c projectplan <file>` prints: the workspace, the build
 * order, every project's files, folders, build actions and its build plan; and `forge-c fpk <file.fpk>`: the manifest
 * as pkReadManifest reads it and every entry. The engine `vm` packs the program with the VM in C (build/cvm.c), `native` builds it with the builder. */

/* ---- the collector of the command line: the warnings printed when they come, each once ---- */
typedef struct PjOut { FcCtx* c; FcList* seen; FcBuf* err; } PjOut;
static bool pjSameDiag(const FcDiagnostic* o, const FcDiagnostic* d) {
    return o->line == d->line && o->severity == d->severity && o->column == d->column && fcSameText(o->message, d->message) && fcSameText(o->code, d->code) && fcSameText(o->file, d->file);
}
/* the warnings of a step (its context): those not reported yet into `err` - or to pjOnWarning (the collector of a build that reports) */
static void (*pjOnWarning)(const FcDiagnostic* d);
static void pjForwardWarnings(PjOut* out, FcCtx* step) {
    int i, k;
    for (i = 0; i < step->diags->count; i++) {
        const FcDiagnostic* d = (const FcDiagnostic*)step->diags->items[i];
        bool seen = false;
        if (d->severity != FC_SEV_WARNING) continue;
        for (k = 0; k < out->seen->count; k++) if (pjSameDiag((const FcDiagnostic*)out->seen->items[k], d)) { seen = true; break; }
        if (seen) continue;
        {
            /* (a copy in the caller's context: the step's memory may go before it - pjEffectiveModeName) */
            FcDiagnostic* copy = (FcDiagnostic*)fcAlloc(out->c, sizeof *copy);
            *copy = *d;
            copy->message = fcStr(out->c, d->message); copy->code = fcStr(out->c, d->code); copy->file = fcStr(out->c, d->file);
            fcListAdd(out->c, out->seen, copy);
            d = copy;
        }
        if (pjOnWarning) pjOnWarning(d);   /* (a build that reports: the report has it, tools/report.c) */
        else fcDiagLogLine(out->err, d);
    }
}

/* ---- the link of a plan in a step of its own ---- */
static void pjStepInit(FcCtx* step) { fcCtxInit(step); step->collecting = true; }
/* the native build of a plan: nbBuild links the plan (NbBuild.link) */
static FcLinked* pjNbLink(FcCtx* c, const NbBuild* b, const FgOptions* o, FcNatives** registry, const char* kind) {
    PjLinkIn in;
    FcLinked* linked;
    memset(&in, 0, sizeof in);
    in.plan = (PjPlan*)b->project;
    in.prelude = b->prelude;
    in.storeRoot = b->storeRoot;
    in.o = o;
    in.toolchainKind = kind;
    in.modeOverride = -1;
    linked = pjLink(c, &in, registry);
    return linked;
}
/* the Win32 resources of the build (the .rc and .res files with the build action build, build/builder.c nbResourcesFor): those of the project the program is - not
 * of the libraries it references; NULL: no project (a file, the files of the command line) */
static FcList* pjNbWin32Resources(FcCtx* c, const NbBuild* b) {
    const PjPlan* plan = (const PjPlan*)b->project;
    (void)c;
    if (b->link != pjNbLink || !plan || plan->files || !plan->project) return NULL;
    return plan->project->win32Resources;
}
/* what the log says of them: those linked without an entry in the project file, and those of the libraries, which are not */
static void pjNbWin32Notes(FcCtx* c, const NbBuild* b, FcBuf* log) {
    const PjPlan* plan = (const PjPlan*)b->project;
    int i;
    if (!pjNbWin32Resources(c, b)) return;
    for (i = 0; i < plan->project->items->count; i++) {
        const PjItem* it = (const PjItem*)plan->project->items->items[i];
        if (!it->win32 || it->by == PJ_BY_ENTRY || it->by == PJ_BY_PATTERN) continue;
        if (!it->includedBy) fcBufFmt(log, "Win32 resource '%s': linked into the program (\"ignore\" in buildActions leaves it out).\n", it->path);
        else if (nbEndsWithI(it->path, ".res")) fcBufFmt(log, "Win32 resource '%s': not linked, '%s' is (an entry in buildActions links it as well).\n", it->path, it->includedBy);
    }
    for (i = 0; i < plan->libraries->count; i++) {
        const PjLoaded* l = ((const PjLibrary*)plan->libraries->items[i])->project;
        if (l->win32Resources->count > 0) fcBufFmt(log, "Win32 resources of the library '%s' (%d): not linked - put them into the program's project.\n", l->project->name, l->win32Resources->count);
    }
}
/* the files of a project and its libraries that lie where they are not built (PjLoaded.notes) */
static void pjFileNotes(FcCtx* c, const PjPlan* plan, FcBuf* out) {
    int i, k;
    (void)c;
    if (!plan->project) return;
    for (k = 0; k < plan->project->notes->count; k++) fcBufFmt(out, "%s: note: %s\n", plan->project->project->name, (const char*)plan->project->notes->items[k]);
    for (i = 0; i < plan->libraries->count; i++) {
        const PjLoaded* l = ((const PjLibrary*)plan->libraries->items[i])->project;
        for (k = 0; k < l->notes->count; k++) fcBufFmt(out, "%s: note: %s\n", l->project->name, (const char*)l->notes->items[k]);
    }
}
/* the project the program is (its desktop entry and file types, build/desktop.c); NULL: no project */
static const PjProject* pjNbProject(const NbBuild* b) {
    const PjPlan* plan = (const PjPlan*)b->project;
    if (b->link != pjNbLink || !plan || plan->files || !plan->project) return NULL;
    return plan->project->project;
}
/* the plan linked for the VM (a plugin's bytecode, build/plugin.c): with its store (the natives of its projects) */
static FcLinked* pjNbVmLink(FcCtx* c, const NbBuild* b, FcNatives** registry, FcStore** store) {
    PjLinkIn in;
    memset(&in, 0, sizeof in);
    in.plan = (PjPlan*)b->project;
    in.prelude = b->prelude;
    in.storeRoot = b->storeRoot;
    in.modeOverride = b->mode;
    in.floatWidthOverride = b->floatWidth;
    in.intWidthOverride = b->intWidth;
    in.storeOut = store;
    return pjLink(c, &in, registry);
}
/* (for the generator: the natives of the plan's projects in its store, before the installed packages) */
static void pjNbOverlay(FcCtx* c, const NbBuild* b, FcStore* store) { pjOverlayRegister(c, store, (const PjPlan*)b->project, b->mode); }
/* the folders of the native build `b` of a project (projectmodel.c, "the folders of a build") */
static void pjBuildFolders(FcCtx* c, NbBuild* b, const PjPlan* plan, const char* tag, const char* mode, int quick) {
    const char* dir = plan->project->project->directory;
    const char* sources = nbCombine(c, pjNativesFolder(c, dir, tag), "c");
    b->sourcesDir = sources;
    b->objectsDir = pjObjectFolder(c, dir, tag, NULL, mode, quick);
    if (streq0(tag, "debug")) b->debugDir = sources;
}
/* pjCheck: the plan compiled (VM: no target; a native build: for the target) */
static void pjCheck(FcCtx* step, PjPlan* plan, const char* prelude, const char* storeRoot, const FgTarget* target) {
    PjLinkIn in;
    FgOptions o;
    FcLinked* linked;
    memset(&in, 0, sizeof in);
    in.plan = plan; in.prelude = prelude; in.storeRoot = storeRoot; in.modeOverride = -1;
    if (target) {
        memset(&o, 0, sizeof o);
        o.target = target; o.mode = -1; o.stripping = -1; o.optimize = -1;
        in.o = &o;
        in.toolchainKind = NULL;
    }
    linked = pjLink(step, &in, NULL);
    (void)linked;
}
/* EffectiveModeName: the mode the program gets (-m, the project, the tags of its files) - a compile of the sources */
static const char* pjEffectiveModeName(PjOut* out, PjPlan* plan, const char* prelude, const char* storeRoot, const FgTarget* target, int modeOverride, int floatWidth) {
    FcCtx step;
    PjLinkIn in;
    FgOptions o;
    const char* volatile name = NULL;
    memset(&in, 0, sizeof in);
    in.plan = plan; in.prelude = prelude; in.storeRoot = storeRoot; in.modeOverride = modeOverride; in.floatWidthOverride = floatWidth;
    if (target) {
        memset(&o, 0, sizeof o);
        o.target = target; o.mode = modeOverride; o.stripping = -1; o.optimize = -1; o.floatWidth = floatWidth;
        in.o = &o;
        in.toolchainKind = NULL;
    }
    pjStepInit(&step);
    FC_TRY(&step) {
        FcLinked* linked = pjLink(&step, &in, NULL);
        name = linked->mode == 0 ? "debug" : linked->mode == 2 ? "performance" : "release";
    } FC_CATCH(&step) {
        pjForwardWarnings(out, &step);
        /* (the error goes to the caller's context) */
        out->c->err = step.err;
        fcRethrow(out->c);
    } FC_END_TRY;
    pjForwardWarnings(out, &step);
    fcCtxFree(&step);   /* (only its mode was wanted: the link goes - the build links again) */
    return name;
}

/* the log of the monitor of a build (BuildMonitor with a log: publish, --all) - NULL: none */
static FcBuf* pjMonitorOut;

/* ---- pjPackLibrary ---- */
static bool pjInList(const FcList* l, const void* x) { int i; for (i = 0; i < l->count; i++) if (l->items[i] == x) return true; return false; }
static const char* pjPackLibrary(FcCtx* c, PjOut* out, PjPlan* plan, const char* outputDirectory, const char* prelude, const char* storeRoot, bool log) {
    PjLoaded* project = plan->project;
    const char* volatile import;
    const char* version;
    const char* outDir;
    const char* workDir;
    const char* preludePath;
    FcList* imports = fcListNew(c);
    FcList* resourceKeys = fcListNew(c);
    FcList* resourceValues = fcListNew(c);
    PkManifest* manifest;
    PkImport* packageImport;
    FcList* lib = fcListNew(c);
    FcStore store;
    const char* templates;
    FcList* documents = fcListNew(c);
    FcList* files = fcListNew(c);
    const char* forge;
    PkForgeResult result;
    const char* volatile packagePath = NULL;
    int i, k;
    if (project->project->type != PJ_LIBRARY) pjThrow(c, fcFmt(c, "'%s' is a program: only a library is packed.", project->project->name));
    {
        /* Check: it has to compile (and have no entry point) before it is shipped */
        FcCtx step;
        pjStepInit(&step);
        FC_TRY(&step) {
            pjCheck(&step, plan, prelude, storeRoot, NULL);
        } FC_CATCH(&step) {
            pjForwardWarnings(out, &step);
            c->err = step.err;
            fcRethrow(c);
        } FC_END_TRY;
        pjForwardWarnings(out, &step);
        fcCtxFree(&step);   /* (the plan holds nothing of it; packing the standard packages kept the front end of every one: 3.8 GB) */
    }
    { char stepText[512]; snprintf(stepText, sizeof stepText, "Packing %s as a package", project->project->name); fcMonitorStep(6, stepText, 0, 0); }   /* (for a build that reports) */
    import = pjImportName(c, project->project);
    version = pjPackageVersion(c, plan->settings->version);
    outDir = pjFull(c, outputDirectory ? outputDirectory : plan->settings->output ? plan->settings->output : nbCombine(c, project->project->directory, "out"), ".");
    workDir = outputDirectory || plan->settings->output ? nbCombine(c, outDir, fcFmt(c, "obj-%s", project->project->name)) : nbCombine(c, nbCombine(c, project->project->directory, "obj"), "package");
    nbMkdirs(c, workDir);
    FC_TRY(c) {
        preludePath = nbCombine(c, workDir, fcFmt(c, "%s.fire", import));
        nbWriteText(c, preludePath, pjFlatten(c, plan->sources, imports, resourceKeys, resourceValues, project->project->directory, plan->settings));
        manifest = pkManifestNew(c);
        manifest->name = project->project->name;
        manifest->version = version;
        manifest->author = plan->settings->author ? plan->settings->author : "";
        manifest->description = plan->settings->description ? plan->settings->description : "";
        manifest->license = plan->settings->license ? plan->settings->license : "";
        for (i = 0; i < plan->libraries->count; i++) {
            PjLibrary* l = (PjLibrary*)plan->libraries->items[i];
            for (k = 0; k < project->project->references->count; k++) {
                const PjReference* r = (const PjReference*)project->project->references->items[k];
                if (pjRefIsProject(r) && streq0(pjFull(c, pjReplaceChar(c, r->project, '\\', '/'), project->project->directory), l->project->project->filePath)) { fcListAdd(c, lib, l); break; }
            }
        }
        packageImport = pkImportNew(c, import);
        packageImport->prelude = preludePath;
        packageImport->native = plan->native ? plan->native->native : NULL;
        packageImport->standard = project->project->standard;
        if (resourceKeys->count > 0) { packageImport->resourceKeys = resourceKeys; packageImport->resourceValues = resourceValues; }
        if (project->project->drivers && project->project->drivers->count > 0) packageImport->drivers = fcListCopy(c, project->project->drivers);
        if (project->project->serializable == 0) packageImport->serializable = 0;
        for (i = 0; i < lib->count; i++) { fcListAdd(c, packageImport->requires, (void*)((PjLibrary*)lib->items[i])->importName); fcListAdd(c, manifest->dependencies, (void*)((PjLibrary*)lib->items[i])->project->project->name); }
        memset(&store, 0, sizeof store);
        store.root = storeRoot;
        pjOverlayRegister(c, &store, plan, -1);   /* (the store as the check left it: the overlay of the plan) */
        for (i = 0; i < imports->count; i++) {
            const char* name = (const char*)imports->items[i];
            const char* lower = pjLower(c, name);
            const char* provider = NULL;
            bool bridge = false;
            size_t b;
            if (pjIEq(name, import) || pjListHasIgnoreCase(packageImport->requires, name)) continue;
            fcListAdd(c, packageImport->requires, (void*)name);
            for (b = 0; b < sizeof fcStandardBridges / sizeof fcStandardBridges[0]; b++) if (streq0(lower, fcStandardBridges[b])) bridge = true;
            if (bridge) provider = fcFmt(c, "fire-%s", lower);
            else {
                bool isLib = false;
                for (k = 0; k < lib->count; k++) if (pjIEq(((PjLibrary*)lib->items[k])->importName, name)) isLib = true;
                if (!isLib) { FcPkgImport* pi = fcStoreFindImport(c, &store, name); provider = pi ? pi->packageName : NULL; }
            }
            if (provider && !fcListHasStr(manifest->dependencies, provider)) fcListAdd(c, manifest->dependencies, (void*)provider);
        }
        for (i = 0; i < plan->packages->count; i++) {
            const char* name = ((const PjReference*)plan->packages->items[i])->package;
            if (!fcListHasStr(manifest->dependencies, name)) fcListAdd(c, manifest->dependencies, (void*)name);
        }
        fcListAdd(c, manifest->imports, packageImport);
        templates = nbCombine(c, project->project->directory, "templates");
        if (nbDirExists(templates)) manifest->templates = templates;
        pjEnumerate(c, project->project->directory, files, NULL);
        for (i = 0; i < files->count; i++) if (pkIsDocumentName(c, (const char*)files->items[i])) fcListAdd(c, documents, (void*)nbCombine(c, project->project->directory, (const char*)files->items[i]));
        if (documents->count > 1) qsort(documents->items, (size_t)documents->count, sizeof(void*), pkCmpOrdinalQ);
        if (documents->count > 0) manifest->documents = documents;
        manifest->generators = project->project->generators;   /* (project/generators.c: what the package adds to forge and spark) */
        manifest->spark = project->project->spark;
        forge = nbCombine(c, workDir, "package.json");
        nbWriteText(c, forge, pkManifestToJson(c, manifest));
        result = pkForge(c, forge, outDir);
        packagePath = result.packagePath;
    } FC_CATCH(c) {
        nbDeleteTree(c, workDir);
        fcRethrow(c);
    } FC_END_TRY;
    nbDeleteTree(c, workDir);
    if (log && pjMonitorOut) fcBufFmt(pjMonitorOut, "Packed %s\n", packagePath);   /* (frLogLine: a publish's log) */
    return packagePath;
}

/* ---- ChooseEngine ---- */
static const char* pjChooseEngine(FcCtx* c, const char* given, const char* configured, const char* targetName, NbConfig* config, FcBuf* err) {
    const FgTarget* volatile target = NULL;
    bool foreign;
    FC_TRY(c) {
        if (targetName || config->target) target = nbResolveTarget(c, config, targetName);
    } FC_CATCH(c) {
        if (!(c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "native-config: "))) fcRethrow(c);
    } FC_END_TRY;
    foreign = (target && !streq0(target->name, fgHostTarget()->name)) || (!target && targetName);
    if (given && streq0(given, "vm") && foreign) {
        if (err) fcBufFmt(err, "--engine vm cannot build for the target '%s': the VM runs only on this machine (%s). Leave out --engine or use --engine native.\n", target ? target->name : targetName, fgHostTarget()->name);
        return NULL;
    }
    if (foreign) return "native";
    return given ? given : configured ? pjLower(c, configured) : "vm";
}
/* Strippings.Parse */
static int pjStrippingParse(FcCtx* c, const char* s) {
    const char* l;
    int i;
    if (!s) return -1;
    if (strlen(s) == 1 && s[0] >= '0' && s[0] <= '3') return s[0] - '0';
    l = pjLower(c, pjTrim(c, s));
    for (i = 0; i < 4; i++) if (streq0(l, pjStrippings[i])) return i;
    return -1;
}
/* the project's settings in the configuration of a build: stripping and direction (StrippingOf, OptimizeOf with the plan) */
static void pjApplyBuildSettings(FcCtx* c, NbConfig* config, const PjPlan* plan) {
    int s = pjStrippingParse(c, plan->settings->stripping);
    if (!config->strippingFromCommandLine && s >= 0) config->stripping = s;
    if (!config->optimizeFromCommandLine && plan->settings->optimize) {
        const char* o = pjLower(c, plan->settings->optimize);
        if (streq0(o, "speed")) config->optimize = 0;
        else if (streq0(o, "size")) config->optimize = 1;
    }
}
static bool pjIsProjectFile(const char* path) {
    const char* dot = strrchr(path, '.');
    return dot && (pjIEq(dot, ".fireproj") || pjIEq(dot, ".firesln"));
}

/* ---- `forge-c build <project|solution>` ---- */
typedef struct PjBuildArgs {
    const char* file; const char* output; const char* targetName; const char* toolchainName; const char* configFile; const char* linkage; const char* engine; const char* projectName;
    const char* host;   /* --host <program> (linkage plugin) */
    int mode, floatWidth, stripping, optimize, quick, split;
    bool keepAll, keep, stats, all, check;
    FcList* defines;
    /* (tools/commands.c) -i, --debug-info (pjDebugToolchain); planHook: the overlays, -D and --types in each plan of the command */
    int intWidth;
    bool debugInfo;
    void (*planHook)(FcCtx* c, const void* state, PjPlan* plan);
    const void* hookState;
} PjBuildArgs;
/* pjDebugToolchain: a copy (through JSON: without MachineChoice) without optimisation, with debug information, not stripped */
static NbToolchain* pjDebugToolchain(FcCtx* c, const NbToolchain* t) {
    NbToolchain* copy = (NbToolchain*)fcAlloc(c, sizeof *copy);
    *copy = *t;
    copy->optimization = streq0(nbKind(t), "msvc") ? "/Od /Zi" : "-O0 -g";
    copy->strip = 0;
    copy->machineChoice = false;
    return copy;
}
static NbConfig* pjConfigFor(FcCtx* c, const PjBuildArgs* a, const char* projectFile) {
    NbConfig* config;
    if (a->configFile) config = nbConfigLoad(c, a->configFile);
    else config = nbConfigFindFor(c, projectFile);
    /* KeepAll */
    if (a->stats) config->stats = true;
    if (a->keepAll) { config->stripping = 0; config->strippingFromCommandLine = true; }
    else if (a->stripping >= 0) { config->stripping = a->stripping; config->strippingFromCommandLine = true; }
    if (a->optimize >= 0) { config->optimize = a->optimize; config->optimizeFromCommandLine = true; }
    if (a->linkage) config->linkage = a->linkage;
    if (a->host) config->host = a->host;
    if (a->split >= 0) config->split = a->split;
    if (a->quick >= 0) config->quick = a->quick;
    return config;
}
/* the copies of the build action asset next to the program (CopyContent / ReportCopyContent) */
static void pjCopyContent(FcCtx* c, const PjPlan* plan, const char* folder, FcBuf* out, FcBuf* err, bool report) {
    FcList* items = pjContentItemsOf(c, plan);
    PjCopyResult r;
    int i;
    if (items->count == 0) return;
    r = pjContentCopyTo(c, items, folder);
    if (report) {
        for (i = 0; i < r.problems->count; i++) fcBufFmt(out, "%s: warning: could not copy %s\n", plan->project->project->name, (const char*)r.problems->items[i]);
        fcBufFmt(out, "%s: %d file%s (build action asset) copied next to the program", plan->project->project->name, r.copied->count, r.copied->count == 1 ? "" : "s");
        if (r.upToDate > 0) fcBufFmt(out, ", %d up to date", r.upToDate);
        fcBufStr(out, ".\n");
        return;
    }
    for (i = 0; i < r.problems->count; i++) fcBufFmt(err, "warning: %s\n", (const char*)r.problems->items[i]);
    if (r.copied->count > 0) fcBufFmt(out, "%d file%s copied next to the program (%d up to date)\n", r.copied->count, r.copied->count == 1 ? "" : "s", r.upToDate);
}
static const char* nsDescribe(FcCtx* c);   /* (project/standard.c: CompileErrors.Describe) */
/* the line of an error of a compile (DescribeErrors) */
static void pjDescribeErrors(FcCtx* c, FcBuf* err) {
    FcList* diags = fcDiagnosticsOf(c, &c->err, NULL);
    int i;
    for (i = 0; i < diags->count; i++) fcDiagLogLine(err, (const FcDiagnostic*)diags->items[i]);
}
static bool pjIsCompileErrorKind(FcErrKind k) { return k == FC_ERR_LEX || k == FC_ERR_PRE || k == FC_ERR_PARSE || k == FC_ERR_RESOLVE || k == FC_ERR_TYPECHECK || k == FC_ERR_LINKER || k == FC_ERR_COMPILE || k == FC_ERR_NOTSUPPORTED; }

/* the monitor of a build (BuildMonitor with a log): the lines of the tools as they run */
static void pjMonitorLine(const char* text, size_t n) {
    size_t e = n;
    while (e > 0 && (text[e - 1] == '\r' || text[e - 1] == '\n')) e--;
    if (pjMonitorOut) { fcBufPut(pjMonitorOut, text, e); fcBufChar(pjMonitorOut, '\n'); }
}

/* BuildPlanned (and BuildProgram of the report) for the engine vm: the program linked with the plan and packed with the VM in C (build/cvm.c) into output,
 * else <project>/out/<tag>/<name>; the Copy files next to it, then `<full path> (<n> bytes)`. A compile error goes to the caller (DescribeErrors). */
static int pjBuildVmProgram(FcCtx* c, PjOut* po, const PjBuildArgs* a, PjPlan* plan, const char* prelude, const char* storeRoot, const char* const output, FcBuf* out, FcBuf* err, bool report) {
    const char* volatile program = output;
    const char* full;
    FcCtx step;
    PjLinkIn in;
    nvStoreRoot = storeRoot;
    if (!program) {
        const char* mode = a->mode >= 0 ? (a->mode == 0 ? "debug" : a->mode == 2 ? "performance" : "release")
            : pjEffectiveModeName(po, plan, prelude, storeRoot, NULL, a->mode, a->floatWidth);
        program = pjProgramPath(c, plan->project->project->directory, plan->project->project->name, pjBuildTag(c, mode, NULL, NULL), NV_EXTENSION);   /* (ProgramPath(..., windows): .exe) */
    }
    full = pjFull(c, program, ".");
    nbMkdirs(c, fcDirectoryName(c, full));
    memset(&in, 0, sizeof in);
    in.plan = plan; in.prelude = prelude; in.storeRoot = storeRoot; in.modeOverride = a->mode; in.floatWidthOverride = a->floatWidth; in.intWidthOverride = a->intWidth;
    pjStepInit(&step);
    FC_TRY(&step) {
        FcStore* store = NULL;
        FcNatives* registry = NULL;
        FcLinked* linked;
        FcList* libraries;
        const char* error = NULL;
        in.storeOut = &store;
        linked = pjLink(&step, &in, &registry);
        libraries = nvEnsureLibraries(&step, linked, store, registry, err);
        if (!nvPack(&step, linked, libraries, program, err, &error)) fcThrow(&step, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(&step, "vm: %s", error));
    } FC_CATCH(&step) {
        pjForwardWarnings(po, &step);
        c->err = step.err;
        fcRethrow(c);
    } FC_END_TRY;
    pjForwardWarnings(po, &step);
    pjCopyContent(c, plan, fcDirectoryName(c, full), out, err, report);
    fcBufFmt(out, "%s (%lld bytes)\n", full, nvFileLength(full));
    return 0;
}
/* BuildPlanned for the engine native (one project; `report`: the text reporter of --all - BuildProgram/NativeOutcome) - returns the exit code */
static int pjBuildProgram(FcCtx* c, PjOut* po, const PjBuildArgs* a, PjPlan* plan, const char* prelude, const char* storeRoot, FcBuf* out, FcBuf* err, bool report, const char** error) {
    NbConfig* config = pjConfigFor(c, a, plan->project->project->filePath);
    const char* engine = pjChooseEngine(c, a->engine, plan->settings->engine ? plan->settings->engine : config->engine, a->targetName ? a->targetName : plan->settings->target, config, err);
    const FgTarget* target;
    NbToolchain* toolchain;
    bool files;
    const char* volatile output = report ? plan->settings->output : a->output ? a->output : plan->settings->output;
    const char* to;
    const char* tag = NULL;     /* (NULL: into a folder of its own, `-o` or `output`) */
    const char* tagMode = NULL;
    NbBuild b;
    NbResult r;
    FcCtx step;
    volatile int result = 0;
    int i;
    if (!engine) return 2;
    pjFileNotes(c, plan, out);
    if (!streq0(engine, "native")) return pjBuildVmProgram(c, po, a, plan, prelude, storeRoot, output, out, err, report);
    target = nbResolveTarget(c, config, a->targetName ? a->targetName : plan->settings->target);
    toolchain = nbResolveToolchain(c, config, target, a->toolchainName ? a->toolchainName : plan->settings->toolchain, NB_PURPOSE_BUILD);
    if (a->debugInfo) toolchain = pjDebugToolchain(c, toolchain);
    files = streq0(nbKind(toolchain), "files");
    if (!a->linkage && plan->settings->linkage) config->linkage = plan->settings->linkage;
    if (report && files) output = NULL;
    pjApplyBuildSettings(c, config, plan);
    if (output) to = output;
    else {
        const char* mode = a->mode >= 0 ? (a->mode == 0 ? "debug" : a->mode == 2 ? "performance" : "release")
            : pjEffectiveModeName(po, plan, prelude, storeRoot, target, a->mode, a->floatWidth);
        tagMode = mode;
        tag = pjBuildTag(c, mode, target, toolchain);
        to = files ? pjOutputFolder(c, plan->project->project->directory, tag)
                   : pjProgramPath(c, plan->project->project->directory, plan->project->project->name, tag, target->programExtension);
    }
    nbMkdirs(c, files ? pjFull(c, to, ".") : fcDirectoryName(c, pjFull(c, to, ".")));
    memset(&b, 0, sizeof b);
    b.prelude = prelude; b.storeRoot = storeRoot; b.mode = a->mode; b.floatWidth = a->floatWidth; b.intWidth = a->intWidth; b.keepSources = a->keep;
    b.link = pjNbLink;
    b.overlay = pjNbOverlay;
    b.vmLink = pjNbVmLink;
    b.project = plan;
    b.projectName = plan->project->project->name;
    if (tag && !files) pjBuildFolders(c, &b, plan, tag, tagMode, config->quick);
    pjStepInit(&step);
    if (report) step.diags = fcListNew(&step);
    FC_TRY(&step) {
        r = nbBuild(&step, &b, config, target, toolchain, to);
    } FC_CATCH(&step) {
        if (!report) {
            /* (without a report the error of the compiler goes to the caller) */
            pjForwardWarnings(po, &step);
            c->err = step.err;
            fcRethrow(c);
        }
        /* BuildSafe: the errors and the warnings are the result's */
        r.ok = false; r.output = to; r.error = NULL;
        if (step.err.kind == FC_ERR_NATIVE) r.log = fcFmt(&step, "Not supported by the native backend yet: %s", step.err.message);
        else if (pjIsCompileErrorKind(step.err.kind)) r.log = nsDescribe(&step);   /* (BuildSafe: CompileErrors.Describe) */
        else { c->err = step.err; fcRethrow(c); }
        {
            FcList* diags = fcDiagnosticsOf(&step, &step.err, NULL);
            FcList* all = fcListNew(&step);
            for (i = 0; i < diags->count; i++) fcListAdd(&step, all, diags->items[i]);
            for (i = 0; i < step.diags->count; i++) fcListAdd(&step, all, step.diags->items[i]);
            step.diags = all;
        }
        result = -1;
    } FC_END_TRY;
    if (!report) {
        pjForwardWarnings(po, &step);
        if (*r.log) { fcOut8(out, r.log); if (!fcEndsWith(r.log, "\n")) fcBufChar(out, '\n'); }
        if (!r.ok) {
            if (r.error) fcBufFmt(err, "error %s: %s\n", r.config || strstr(r.error, "was not found") ? "E7003" : "E7002", r.error);
            fcBufFmt(err, "The native build for %s failed.\n", target->name);
            return 1;
        }
        pjCopyContent(c, plan, files ? r.output : fcDirectoryName(c, pjFull(c, r.output, ".")), out, err, false);
        fcBufFmt(out, "%s (native, target %s, toolchain %s)\n", r.output, target->name, nbKind(toolchain));
        return 0;
    }
    /* NativeOutcome: the log, the diagnostics (errors and warnings of the build), the copies, the program */
    if (r.log && *r.log) { fcOut8(out, r.log); if (!fcEndsWith(r.log, "\n")) fcBufChar(out, '\n'); }
    if (r.error) {
        FcDiagnostic* d = (FcDiagnostic*)fcAlloc(&step, sizeof *d);
        d->line = 0; d->message = r.error; d->severity = FC_SEV_ERROR; d->code = r.config || strstr(r.error, "was not found") ? "E7003" : "E7002";
        fcListInsert(&step, step.diags, 0, d);
    }
    for (i = 0; i < step.diags->count; i++) fcDiagLogLine(err, (const FcDiagnostic*)step.diags->items[i]);
    if (!r.ok) {
        const FcDiagnostic* first = NULL;
        FcBuf line = {0};
        for (i = 0; i < step.diags->count && !first; i++) if (((const FcDiagnostic*)step.diags->items[i])->severity == FC_SEV_ERROR) first = (const FcDiagnostic*)step.diags->items[i];
        fcBufStr(&line, "");
        if (first) { fcDiagLogLine(&line, first); line.len--; line.p[line.len] = 0; }
        else fcBufFmt(&line, "The native build for %s failed.", target->name);
        *error = fcBufDone(c, &line);
        fcBufFmt(out, "%s: The native build for %s failed.\n", plan->project->project->name, target->name);
        return 1;
    }
    (void)result;
    pjCopyContent(c, plan, files ? r.output : fcDirectoryName(c, pjFull(c, r.output, ".")), out, err, true);
    fcBufFmt(out, "%s (native, target %s, toolchain %s)\n", r.output, target->name, nbKind(toolchain));
    fcBufFmt(out, "%s: built %s (%s).\n", plan->project->project->name, r.output, target->name);
    return 0;
}

/* `--all` (ReportBuildAll with the text reporter) */
static int pjBuildAll(FcCtx* c, PjOut* po, const PjBuildArgs* a, PjWorkspace* w, const char* prelude, const char* storeRoot, FcBuf* out, FcBuf* err) {
    FcList* order = pjBuildOrder(w);
    FcList* failed = fcListNew(c);
    int succeeded = 0, skipped = 0, i, k;
    const char* firstError = NULL;
    if (order->count == 0) {
        fcBufStr(out, "error: The solution has no project to build.\n");
        fcBufStr(err, "The solution has no project to build.\n");
        return 2;
    }
    for (i = 0; i < order->count; i++) {
        PjLoaded* project = (PjLoaded*)order->items[i];
        FcList* refs = pjReferencedProjects(w, project);
        PjLoaded* broken = NULL;
        PjPlan* volatile plan = NULL;
        const char* volatile failure = NULL;
        fcBufFmt(out, "------ %d/%d %s (%s) ------\n", i + 1, order->count, project->project->name, project->project->type == PJ_LIBRARY ? "library" : "program");
        for (k = 0; k < refs->count && !broken; k++) if (pjInList(failed, refs->items[k])) broken = (PjLoaded*)refs->items[k];
        if (broken) {
            fcListAdd(c, failed, project);
            skipped++;
            fcBufFmt(out, "%s: skipped - the library %s it references did not build.\n", project->project->name, broken->project->name);
            continue;
        }
        FC_TRY(c) {
            plan = pjPlanOrThrow(w, project);
            if (a->planHook) a->planHook(c, a->hookState, plan);
        } FC_CATCH(c) {
            if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
            failure = c->err.message;
        } FC_END_TRY;
        if (!failure) {
            FC_TRY(c) {
                if (plan->project->project->type == PJ_LIBRARY) {
                    NbConfig* config = pjConfigFor(c, a, plan->project->project->filePath);
                    const char* engine = pjChooseEngine(c, a->engine, plan->settings->engine ? plan->settings->engine : config->engine, a->targetName ? a->targetName : plan->settings->target, config, NULL);
                    const FgTarget* target = engine && streq0(engine, "native") ? nbResolveTarget(c, config, a->targetName ? a->targetName : plan->settings->target) : NULL;
                    FcCtx step;
                    pjStepInit(&step);
                    FC_TRY(&step) {
                        pjCheck(&step, plan, prelude, storeRoot, target);
                    } FC_CATCH(&step) {
                        FcList* errors;
                        pjForwardWarnings(po, &step);
                        if (!pjIsCompileErrorKind(step.err.kind) && step.err.kind != FC_ERR_PROJECT && step.err.kind != FC_ERR_PACKAGE) { c->err = step.err; fcRethrow(c); }
                        errors = fcDiagnosticsOf(&step, &step.err, NULL);
                        for (k = 0; k < errors->count; k++) fcDiagLogLine(err, (const FcDiagnostic*)errors->items[k]);
                        failure = errors->count > 0 ? ((const FcDiagnostic*)errors->items[0])->message : "it does not compile";
                    } FC_END_TRY;
                    if (!failure) {
                        pjForwardWarnings(po, &step);
                        succeeded++;
                        fcBufFmt(out, "%s: compiled%s (a library: its code goes into the programs that import it).\n", project->project->name, target ? fcFmt(c, " for %s", target->name) : "");
                        fcCtxFree(&step);
                    }
                } else {
                    const char* error = NULL;
                    int exit = pjBuildProgram(c, po, a, plan, prelude, storeRoot, out, err, true, &error);
                    if (exit == 0) succeeded++;
                    else failure = error ? error : "the build failed";
                }
            } FC_CATCH(c) {
                if (c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "native-config: ")) failure = c->err.message + 15;
                /* (a file that cannot be read or written: that project fails and says so, the others go on) */
                else if (c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "failed: ")) failure = fcFmt(c, "forge-c: %s", c->err.message + 8);
                else if (c->err.kind == FC_ERR_PACKAGE || c->err.kind == FC_ERR_PROJECT) failure = c->err.message;
                else if (c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "vm: ")) failure = c->err.message + 4;
                else if (pjIsCompileErrorKind(c->err.kind) || c->err.kind == FC_ERR_NATIVE) {
                    FcList* errors = fcDiagnosticsOf(c, &c->err, NULL);
                    for (k = 0; k < errors->count; k++) fcDiagLogLine(err, (const FcDiagnostic*)errors->items[k]);
                    failure = errors->count > 0 ? ((const FcDiagnostic*)errors->items[0])->message : c->err.message;
                } else fcRethrow(c);
            } FC_END_TRY;
        }
        if (failure) {
            fcListAdd(c, failed, project);
            if (!firstError) firstError = fcFmt(c, "%s: %s", project->project->name, failure);
            fcBufFmt(out, "%s: error: %s\n", project->project->name, pjTrimEndWs(c, failure));
        }
    }
    fcBufFmt(out, "Projects: %d succeeded, %d failed, %d skipped.\n", succeeded, failed->count - skipped, skipped);
    if (failed->count > 0 && firstError) fcBufFmt(err, "%s\n", firstError);
    return failed->count == 0 ? 0 : 1;
}

static int pjBuildMain(PjBuildArgs* a, const char* prelude, const char* storeRoot) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    FcBuf out = {0}, err = {0};
    PjOut po;
    volatile int result = 0;
    fcCtxInit(c);
    fcBufStr(&out, "");
    fcBufStr(&err, "");
    po.c = c; po.seen = fcListNew(c); po.err = &err;
    pjMonitorOut = &out;
    FC_TRY(c) {
        PjWorkspace* volatile w = NULL;
        PjLoaded* volatile project = NULL;
        PjPlan* volatile plan = NULL;
        bool usage = false;
        if (!nbFileExists(a->file)) { fcBufFmt(&err, "File not found: %s\n", a->file); result = 2; usage = true; }
        if (!usage && a->all) {
            /* (the report: RunReported) */
            FC_TRY(c) {
                w = pjWorkspaceOpen(c, a->file);
            } FC_CATCH(c) {
                if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
                fcBufFmt(&out, "error: %s\n", pjTrimEndWs(c, c->err.message));
                fcBufFmt(&err, "%s\n", c->err.message);
                result = 1; usage = true;
            } FC_END_TRY;
            if (!usage) { nbMonitorLine = pjMonitorLine; result = pjBuildAll(c, &po, a, w, prelude, storeRoot, &out, &err); nbMonitorLine = NULL; }
            usage = true;
        }
        if (!usage) {
            FC_TRY(c) {
                w = pjWorkspaceOpen(c, a->file);
                project = pjSelectProject(w, a->projectName);
                plan = pjPlanOrThrow(w, project);
                if (a->planHook) a->planHook(c, a->hookState, plan);
            } FC_CATCH(c) {
                if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
                fcBufFmt(&err, "%s\n", c->err.message);
                result = 2; usage = true;
            } FC_END_TRY;
        }
        if (!usage) {
            /* BuildPlanned */
            FC_TRY(c) {
                if (plan->project->project->type == PJ_LIBRARY && a->check) {
                    NbConfig* config = pjConfigFor(c, a, plan->project->project->filePath);
                    const FgTarget* target = a->targetName || plan->settings->target ? nbResolveTarget(c, config, a->targetName ? a->targetName : plan->settings->target) : NULL;
                    FcCtx step;
                    pjStepInit(&step);
                    FC_TRY(&step) {
                        pjCheck(&step, plan, prelude, storeRoot, target);
                    } FC_CATCH(&step) {
                        pjForwardWarnings(&po, &step);
                        c->err = step.err;
                        fcRethrow(c);
                    } FC_END_TRY;
                    pjForwardWarnings(&po, &step);
                    fcBufFmt(&out, "%s: compiled%s (a library: its code goes into the programs that import it).\n", plan->project->project->name, target ? fcFmt(c, " for %s", target->name) : "");
                } else if (plan->project->project->type == PJ_LIBRARY && !fcAsciiIEq(a->linkage ? a->linkage : (plan->settings->linkage ? plan->settings->linkage : ""), "plugin")) {
                    /* (a library with linkage "plugin" - `--linkage plugin` or its settings - is built as a plugin: its classes for a program to load, as spark
                     * builds an extension from its sources; without it a library is packed) */
                    const char* bumped = pjAutoVersion(c, plan);   /* (versionAutoIncrement: a pack takes the next number - written back once it is packed) */
                    const char* package = pjPackLibrary(c, &po, plan, a->output, prelude, storeRoot, false);
                    fcBufFmt(&out, "%s (package, import \"%s\")\n", package, pjImportName(c, plan->project->project));
                    if (bumped) {
                        if (pjWriteProjectVersion(c, plan->project->project->filePath, bumped)) fcBufFmt(&out, "%s: version %s (versionAutoIncrement)\n", plan->project->project->name, bumped);
                        else fcBufFmt(&err, "warning: the version %s could not be written into %s\n", bumped, plan->project->project->filePath);
                    }
                } else {
                    const char* error = NULL;
                    result = pjBuildProgram(c, &po, a, plan, prelude, storeRoot, &out, &err, false, &error);
                }
            } FC_CATCH(c) {
                if (c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "native-config: ")) { fcBufFmt(&err, "%s\n", c->err.message + 15); result = 2; }
                else if (c->err.kind == FC_ERR_NATIVE) { fcBufStr(&err, "error E7001: Not supported by the native backend yet: "); fcOut8(&err, c->err.message); fcBufChar(&err, '\n'); result = 1; }
                else if (c->err.kind == FC_ERR_PROJECT || c->err.kind == FC_ERR_PACKAGE) { fcBufFmt(&err, "%s\n", c->err.message); result = 1; }
                else if (c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "vm: ")) { fcBufFmt(&err, "%s\n", c->err.message + 4); result = 1; }
                else if (pjIsCompileErrorKind(c->err.kind)) { pjDescribeErrors(c, &err); result = 1; }
                else fcRethrow(c);
            } FC_END_TRY;
        }
    } FC_CATCH(c) {
        if (c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "failed: ")) { fcBufFmt(&err, "forge-c: %s\n", c->err.message + 8); result = 2; }
        else { fcBufFmt(&err, "forge-c: internal: %s\n", c->err.message ? c->err.message : "?"); result = 2; }
    } FC_END_TRY;
    pjMonitorOut = NULL;
    fwrite(err.p, 1, err.len, stderr);
    fwrite(out.p, 1, out.len, stdout);
    fcBufFree(&out);
    fcBufFree(&err);
    return result;
}
