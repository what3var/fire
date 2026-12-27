/* native/forge/gen/native.c - what drives the generator: the built-in targets, the link of a program for a target (the symbols of the target and of the
 * toolchain, the widths of the target, its imports), fgGenerateSources and `forge-c cgen <options> <file>`, which prints everything a native build would
 * compile: the C of `forge native`, then the natives in C++ and the units, each after `//==== <name>`. */

static const char* const fgImportsEmbedded[] = { "print", "io", "filesystem", "devices", "time", "reflection", "linq" };
static const char* const fgImportsDos[] = { "print", "io", "filesystem", "devices", "time", "console", "machine", "dos", "xms", "x86", "graphics", "windows", "reflection", "linq" };
static const char* const fgImportsWin16[] = { "print", "io", "filesystem", "time", "random", "hash", "json", "compression", "graphics", "windows", "ui", "dialogs", "reflection", "linq" };
static const char* const fgImportsBios16[] = { "print", "time", "console", "machine", "graphics", "windows", "devices", "reflection", "linq" };
static const char* const fgImportsBios16Dos[] = { "print", "time", "console", "machine", "graphics", "windows", "devices", "reflection", "linq", "io", "filesystem", "dos" };
static const char* const fgIncludesEsp32[] = { "freertos/FreeRTOS.h", "freertos/task.h", "freertos/semphr.h" };
/* the ESP8266_RTOS_SDK has the headers of ESP-IDF's FreeRTOS under the same names; its RAM is 80 KB: the stacks of the fire threads are 4 KB and the program's own
 * task 8 KB (FIRE_MAIN_STACK_BYTES, platform/esp8266), the runtime leaves out what the program does not reach (`FIRE_OPTIMIZE_SIZE`: the direction "size") */
static const char* const fgDefinesEsp8266[] = { "FIRE_THREAD_STACK_BYTES=4096", "FIRE_DEBUG_STACK_BYTES=6144" };
static const char* const fgIncludesFreeRtos[] = { "FreeRTOS.h", "task.h", "semphr.h" };
static const char* const fgDefinesBios16Dos[] = { "FIRE_BIOS_MINIDOS=1" };
#define FG_N(a) (int)(sizeof(a) / sizeof((a)[0]))
static const char* const fgArgsPosix[] = { "-pthread" };
static const char* const fgArgsDos16[] = { "-bdos", "-mcmodel=h", "-march=i86", "-mstack-size=32768", "-Wc,-oe=20", "-Wc,-zt=16", "-Wc,-zu", "-fno-stack-check",
    "-Wl,option", "-Wl,stack=32768", "-Wl,option", "-Wl,nodefaultlibs", "-Wl,library", "-Wl,clibl", "-Wl,library", "-Wl,math87l", "-Wl,library", "-Wl,emu87" };
static const char* const fgArgsDos32[] = { "-bdos32a", "-march=i386", "-mstack-size=262144" };
static const char* const fgArgsWin16[] = { "-bwindows", "-mcmodel=h", "-march=i286", "-Wc,-oe=20", "-Wc,-zt=16", "-Wc,-zu", "-fno-stack-check",
    "-Wl,option", "-Wl,stack=32768", "-Wl,option", "-Wl,nodefaultlibs", "-Wl,library", "-Wl,clibl", "-Wl,library", "-Wl,math87l", "-Wl,library", "-Wl,emu87", "-Wl,library", "-Wl,windows", "-Wl,library", "-Wl,shell" };
static const char* const fgArgsBios16[] = { "-bdos", "-mcmodel=h", "-march=i86", "-Wc,-fpc", "-Wc,-oe=20", "-Wc,-zu", "-fno-stack-check",
    "-Wl,option", "-Wl,nodefaultlibs", "-Wl,option", "-Wl,start=_cstart_", "-Wl,option", "-Wl,nofarcalls",
    "-Wl,library", "-Wl,clibl", "-Wl,library", "-Wl,mathl" };
static const char* const fgToolchainsWatcom[] = { "watcom" };
static const char* const fgToolchainsEsp32[] = { "esp-idf" };
static const char* const fgToolchainsWasm[] = { "emscripten" };
/* name, symbols, floatWidth, intWidth, wordWidth, optimize, stack, imports, hal, embedded, extension, display, platform, includes, platformPath, defines, entry, entryKind,
 * externC, compileArgs, toolchain, lineDirectives, supportsThreads, pointerCalls, linkLibs, toolchains, stackTrace, memoryReserve */
static const FgTarget fgTargets[] = {
    { "windows", { "windows" }, 1, 64, 64, 64, 0, 64 * 1024, NULL, -1, "windows", false, ".exe", "Windows", "windows", NULL, 0, NULL, NULL, 0, "main", 0, false, NULL, 0, NULL, true, true, false, NULL, 0, NULL, 0 },
    { "linux", { "linux", "posix" }, 2, 64, 64, 64, 0, 64 * 1024, NULL, -1, "posix", false, "", "Linux", "posix", NULL, 0, NULL, NULL, 0, "main", 0, false, fgArgsPosix, FG_N(fgArgsPosix), NULL, true, true, false, NULL, 0, NULL, 0 },
    { "macos", { "macos", "posix" }, 2, 64, 64, 64, 0, 64 * 1024, NULL, -1, "posix", false, "", "macOS", "posix", NULL, 0, NULL, NULL, 0, "main", 0, false, fgArgsPosix, FG_N(fgArgsPosix), NULL, true, true, false, NULL, 0, NULL, 0 },
    { "esp32", { "esp32", "freertos" }, 2, 32, 64, 32, 0, 8192, fgImportsEmbedded, FG_N(fgImportsEmbedded), "esp32", true, "", "ESP32", "esp32", fgIncludesEsp32, FG_N(fgIncludesEsp32), NULL, NULL, 0, "app_main", 1, true, NULL, 0, "esp-idf", true, true, false, NULL, 0, fgToolchainsEsp32, FG_N(fgToolchainsEsp32), 0, 4096 },
    { "esp8266", { "esp8266", "freertos" }, 2, 32, 64, 32, 1, 4096, fgImportsEmbedded, FG_N(fgImportsEmbedded), "esp8266", true, "", "ESP8266", "esp8266", fgIncludesEsp32, FG_N(fgIncludesEsp32), NULL, fgDefinesEsp8266, FG_N(fgDefinesEsp8266), "app_main", 1, true, NULL, 0, "esp-idf", true, true, false, NULL, 0, fgToolchainsEsp32, FG_N(fgToolchainsEsp32), 0, 1024 },
    { "freertos", { "freertos" }, 1, 32, 64, 32, 0, 8192, fgImportsEmbedded, FG_N(fgImportsEmbedded), "freertos", true, "", "FreeRTOS (sources)", "freertos", fgIncludesFreeRtos, FG_N(fgIncludesFreeRtos), NULL, NULL, 0, "fire_start", 1, true, NULL, 0, "files", true, true, false, NULL, 0, NULL, 0 },
    { "wasm", { "wasm", "browser" }, 2, 64, 64, 32, 0, 64 * 1024, NULL, -1, "wasm", false, ".html", "WebAssembly (browser)", "wasm", NULL, 0, NULL, NULL, 0, "main", 0, false, NULL, 0, "emscripten", true, true, false, NULL, 0, fgToolchainsWasm, FG_N(fgToolchainsWasm) },
    { "dos16", { "dos16", "dos" }, 2, 32, 32, 16, 1, 16384, fgImportsDos, FG_N(fgImportsDos), "dos16", false, ".exe", "DOS (16 bit, real mode)", "dos16", NULL, 0, NULL, NULL, 0, "main", 0, false, fgArgsDos16, FG_N(fgArgsDos16), "watcom", true, true, true, NULL, 0, fgToolchainsWatcom, FG_N(fgToolchainsWatcom), 0, 1024 },
    { "dos32", { "dos32", "dos" }, 2, 64, 64, 32, 1, 65536, fgImportsDos, FG_N(fgImportsDos), "dos32", false, ".exe", "DOS (32 bit, DOS/32A)", "dos32", NULL, 0, NULL, NULL, 0, "main", 0, false, fgArgsDos32, FG_N(fgArgsDos32), "watcom", true, true, true, NULL, 0, fgToolchainsWatcom, FG_N(fgToolchainsWatcom), 0, 4096 },
    { "win16", { "win16", "windows3" }, 2, 32, 32, 16, 1, 16384, fgImportsWin16, FG_N(fgImportsWin16), "win16", false, ".exe", "Windows 3.x", "win16", NULL, 0, NULL, NULL, 0, "fire_win16_main", 0, false, fgArgsWin16, FG_N(fgArgsWin16), "watcom", true, true, true, NULL, 0, fgToolchainsWatcom, FG_N(fgToolchainsWatcom) },
    { "bios16", { "bios16", "bios" }, 2, 32, 32, 16, 1, 16384, fgImportsBios16, FG_N(fgImportsBios16), "bios16", false, "", "BIOS16", "bios16", NULL, 0, NULL, NULL, 0, "main", 0, false, fgArgsBios16, FG_N(fgArgsBios16), "watcom", true, true, true, NULL, 0, fgToolchainsWatcom, FG_N(fgToolchainsWatcom) },
    { "bios16-dos", { "bios16", "bios", "bios16dos" }, 3, 32, 32, 16, 1, 16384, fgImportsBios16Dos, FG_N(fgImportsBios16Dos), "bios16", false, "", "BIOS16 (+IO)", "bios16", NULL, 0, NULL, fgDefinesBios16Dos, FG_N(fgDefinesBios16Dos), "main", 0, false, fgArgsBios16, FG_N(fgArgsBios16), "watcom", true, true, true, NULL, 0, fgToolchainsWatcom, FG_N(fgToolchainsWatcom) },
};
static const FgTarget* fgHostTarget(void) {
#if defined(_WIN32)
    return &fgTargets[0];
#elif defined(__APPLE__)
    return &fgTargets[2];
#else
    return &fgTargets[1];
#endif
}
static const FgTarget* fgTargetNamed(const char* name) {
    size_t i;
    if (!name) return fgHostTarget();
    for (i = 0; i < sizeof fgTargets / sizeof fgTargets[0]; i++) if (fcAsciiIEq(fgTargets[i].name, name)) return &fgTargets[i];
    return NULL;
}
static bool fgTargetHasImport(const FgTarget* t, const char* import) {
    int i;
    if (t->importCount < 0 || fcStartsWith(import, "pkg:")) return true;
    for (i = 0; i < t->importCount; i++) if (streq0(t->imports[i], import)) return true;
    return false;
}

/* ---- the options of a native build (the configuration and the command line of `forge native`) ---- */
typedef struct FgOptions {
    const FgTarget* target;
    int mode;              /* -1: the source decides */
    int intWidth, floatWidth;   /* 0: none */
    int stripping;         /* -1: none (level 3, a debug build too) */
    int optimize;          /* -1: the target's */
    bool split;
    int globalJobs;        /* `"globalJobs"` of fire.native.json (the builder): 0 none, else the GlobalJobsMode + 1 */
    bool openWorld;        /* linkage shared, a plugin: code of others runs with it, which may `resume` what this one throws */
} FgOptions;

static FcDict* fgModuleDependencies(FcLinker* L, FcList* processed);
static FcList* fgSourceTextHashes(FcCtx* c, FcList* processed);
/* The link of one file for a target: toolchainKind is the kind of the toolchain (its symbol for `#if`) */
static FcLinked* fgLinkNativeKind(FcCtx* c, const char* path, const char* preludePath, const char* storeRoot, bool strict, const FgOptions* o, FcNatives** registry, const char* toolchainKind) {
    FcLinker* L = (FcLinker*)fcAlloc(c, sizeof *L);
    FcList* processed = fcListNew(c);
    const uint16_t* src;
    int len, firstUserSource = 1, i, total, intWidth, floatWidth;
    const char* full = fcFullPath(c, ".", path);
    const char* folder = fcDirectoryName(c, full);
    FcProcessed* p;
    FcProcessed** arr;
    FcList* program;
    FcList* sourceModules;
    FcResolveResult* resolved;
    FcCompiled* compiled;
    FcLinked* linked;
    FcDict* notSerializable;
    const uint16_t* userText;
    int userLength, user;
    bool driven = false;
    const FgTarget* t = o->target;
    L->c = c;
    L->store.root = storeRoot;
    L->directiveIntWidth = L->directiveFloatWidth = FC_NULL_INT;
    L->directiveArrayWidth = 0;
    fcDictInit(c, &L->nativeImports, FC_KEY_STR);
    fcDictInit(c, &L->natives, FC_KEY_STR);
    fcNativesInit(c, &L->registry);
    L->executionMode = 1;
#define FIRE_NATIVE(index, name) fcRegisterNative(L, name);
#include "../../tables/natives.def"
#undef FIRE_NATIVE
    fcSetAdd(&L->nativeImports, "print");
    /* the symbols of `#if`: of the target, `native`, of the widths, of the toolchain */
    for (i = 0; i < t->symbolCount; i++) fcSymbolsAdd(c, c->symbols, t->symbols[i]);
    fcSymbolsAdd(c, c->symbols, "native");
    if ((o->floatWidth ? o->floatWidth : t->floatWidth) == 32) fcSymbolsAdd(c, c->symbols, "float32");
    if ((o->intWidth ? o->intWidth : t->intWidth) == 32) fcSymbolsAdd(c, c->symbols, "int32");
    if ((o->intWidth ? o->intWidth : t->intWidth) == 16) fcSymbolsAdd(c, c->symbols, "int16");
    fcSymbolsAdd(c, c->symbols, fcFmt(c, "word%d", t->wordWidth));
    if (toolchainKind && *fgTrim(c, toolchainKind)) fcSymbolsAdd(c, c->symbols, fgTrim(c, toolchainKind));
    c->sharedIncluded = fcListNew(c);
    fcListAdd(c, c->sharedIncluded, (void*)full);
    c->resourcePaths = fcListNew(c);
    c->resourceNames = fcListNew(c);
    c->directiveHook = fcLinkerDirective;
    c->directiveState = L;
    if (!fcReadSource(c, preludePath, &src, &len)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "cannot read the prelude '%s'", preludePath));
    fcListAdd(c, processed, fcPreprocess(c, src, len, folder));
    if (!fcReadSource(c, full, &src, &len)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "cannot read '%s'", path));
    userText = src;
    userLength = len;
    L->ownSource = true;
    p = fcPreprocess(c, src, len, folder);
    L->ownSource = false;
    fcDriverOwnSource(L, p);
    p->name = fcStr(c, fcBaseName(path));
    fcListAdd(c, processed, p);
    firstUserSource += fcInsertPreludes(L, processed);
    c->directiveHook = NULL;
    sourceModules = fcListNew(c);
    for (i = 0; i < processed->count; i++) fcListAdd(c, sourceModules, i == 0 ? (void*)"core" : (void*)((FcProcessed*)processed->items[i])->module);
    arr = (FcProcessed**)fcAlloc(c, sizeof(FcProcessed*) * (size_t)processed->count);
    for (i = 0; i < processed->count; i++) arr[i] = (FcProcessed*)processed->items[i];
    intWidth = o->intWidth ? o->intWidth : L->directiveIntWidth != FC_NULL_INT ? L->directiveIntWidth : t->intWidth;
    c->wideElems = intWidth < 64;
    program = fcParseMultiple(c, arr, processed->count);
    if (c->testDriver && fcTestDriverApply(c, program, processed, firstUserSource)) { fcListAdd(c, sourceModules, NULL); driven = true; }   /* (`forge test`) */
    fcSetArrayWidth(c, intWidth, 0, L->directiveArrayWidth, t->arrayWidth);
    resolved = fcResolve(c, program, &L->natives);
    if (o->openWorld) fcResolveResumes(c, resolved);
    floatWidth = o->floatWidth ? o->floatWidth : L->directiveFloatWidth != FC_NULL_INT ? L->directiveFloatWidth : t->floatWidth;
    if ((o->mode >= 0 ? o->mode : L->executionMode) != 0) resolved->typeNotes = fcDictNew(c, FC_KEY_PTR);   /* (the static types for the generator: not for a debug build, where the values stay as the VM has them) */
    c->programWordWidth = t->wordWidth;   /* (the type checker computes `word` as the target does) */
    fcTypeCheckRun(c, program, resolved, strict, firstUserSource, firstUserSource, intWidth, floatWidth, fcNativeReturnTypes(L));
    fcCheckLinks(c, resolved, &L->store);
    fcDriverCheck(c, L, processed, program, resolved, false);
    compiled = fcCompileWith(c, program, resolved, &L->registry, false, o->globalJobs - 1);
    linked = (FcLinked*)fcAlloc(c, sizeof *linked);
    notSerializable = fcDictNew(c, FC_KEY_STR);
    total = processed->count;
    for (i = 0; i < processed->count; i++) if (((FcProcessed*)processed->items[i])->notSerializable) fcSetAdd(notSerializable, fcFmt(c, "%d", i));
    if (fcDictCount(notSerializable) > 0)
        FC_DICT_EACH(compiled->classes, e) {
            FcRtClass* rc = (FcRtClass*)e->value;
            if (rc->decl && fcDictHas(notSerializable, fcFmt(c, "%d", rc->decl->h.source))) rc->notSerializable = true;
        }
    for (i = 0; i < c->resourcePaths->count; i++) {
        FcResourceEntry* r = (FcResourceEntry*)fcAlloc(c, sizeof *r);
        size_t n = 0;
        uint8_t* data = fcResourceRead(c, (const char*)c->resourcePaths->items[i], &n);   /* (a model: its model file) */
        r->name = (const char*)c->resourceNames->items[i];
        r->data = (uint8_t*)fcAlloc(c, n + 1);
        if (data && n) memcpy((void*)r->data, data, n);
        free(data);
        r->size = n;
        fcListAdd(c, compiled->resources, r);
    }
    for (i = 0; i < c->customUnits->count; i++) fcListAdd(c, compiled->customUnits, c->customUnits->items[i]);
    FC_DICT_EACH(&L->nativeImports, e)
        if (!fgTargetHasImport(t, (const char*)e->key)) {
            FcList* avail = fcListNew(c);
            int k;
            for (k = 0; k < t->importCount; k++) fcListAdd(c, avail, (void*)t->imports[k]);
            fcThrow(c, FC_ERR_LINKER, 0, 0, NULL, fcFmt(c, "The library '%s' is not available on the target '%s' (available: %s).", (const char*)e->key, t->name, fgJoin(c, avail, ", ")));
        }
    linked->program = compiled;
    linked->floatWidth = floatWidth;
    if (floatWidth == 32) fcNarrow(c, compiled, fcNarrowFloat, 32);
    linked->intWidth = intWidth;
    if (intWidth < 64) fcNarrow(c, compiled, fcNarrowInt, intWidth);
    linked->wordWidth = t->wordWidth;
    linked->arrayWide = c->arrayWide;
    linked->firstUserSource = firstUserSource;
    linked->mode = o->mode >= 0 ? o->mode : L->executionMode;
    linked->asmInfo = &L->asmInfo;
    linked->nativeImports = &L->nativeImports;
    fcPackageNativesOf(L, &linked->packageNatives, &linked->packageNativeLibraries, &linked->packageNativeCapabilities);
    linked->sourceFiles = fcListNew(c);
    linked->sourceHashes = fcListNew(c);
    for (i = 0; i < total; i++) { fcListAdd(c, linked->sourceFiles, NULL); fcListAdd(c, linked->sourceHashes, NULL); }
    /* (the user's file is the last source - `forge test`: before the driver, "<tests>", as in the linker; the debugger finds its lines by it) */
    user = driven && total >= 2 ? total - 2 : total - 1;
    if (user >= 0) {
        linked->sourceFiles->items[user] = (void*)full;
        linked->sourceHashes->items[user] = (void*)fcSha256OfText(c, fc8FromU16(c, userText, userLength));
    }
    fcLinkIncludedFiles(c, linked);   /* (the `#include`d files as sources of their own) */
    fcLinkTrace(c, linked, program, processed, NULL, t->stackTrace - 1, user, 1);   /* (the stack traces: docs/spec/STACKTRACE.md) */
    fcLinkStackGuard(linked, NULL);   /* (the check of the stack at the entry of a function: section 14) */
    fcLinkMemoryReserve(linked, NULL);
    linked->optimize = o->optimize >= 0 ? o->optimize : t->optimize;
    fcLinkIncludedModules(c, sourceModules);
    linked->sourceModules = sourceModules;
    linked->moduleDeps = fgModuleDependencies(L, processed);
    linked->sourceTextHashes = fgSourceTextHashes(c, processed);
    *registry = &L->registry;
    (void)userLength;
    return linked;
}

/* fgModuleDependencies without a plan: the modules each module of the sources needs (fcWithDependencies of its import; what cannot be
 * found ends the list) */
static FcDict* fgModuleDependencies(FcLinker* L, FcList* processed) {
    FcCtx* c = L->c;
    FcDict* deps = fcDictNew(c, FC_KEY_STR);
    FcList* modules = fcListNew(c);
    int i, k;
    for (i = 1; i < processed->count; i++) {
        const char* m = ((FcProcessed*)processed->items[i])->module;
        if (m && !fcListHasStr(modules, m)) fcListAdd(c, modules, (void*)m);
    }
    for (i = 0; i < modules->count; i++) {
        const char* module = (const char*)modules->items[i];
        FcList* keys = fcListNew(c);
        FcList* needs = fcListNew(c);
        FcList* kept = fcListNew(c);
        FC_TRY(c) { fcWithDependencies(L, module, fcDictNew(c, FC_KEY_STR), keys); }
        FC_CATCH(c) { } FC_END_TRY;
        for (k = 0; k < keys->count; k++) { const char* key = (const char*)keys->items[k]; if (!streq0(key, module) && !fcListHasStr(needs, key)) fcListAdd(c, needs, (void*)key); }
        for (k = 0; k < needs->count; k++) if (fcListHasStr(modules, (const char*)needs->items[k])) fcListAdd(c, kept, needs->items[k]);
        fcDictPut(deps, module, kept);
    }
    return deps;
}
/* fgSourceTextHashes: the SHA-256 of each processed source */
static FcList* fgSourceTextHashes(FcCtx* c, FcList* processed) {
    FcList* l = fcListNew(c);
    int i;
    for (i = 0; i < processed->count; i++) { FcProcessed* p = (FcProcessed*)processed->items[i]; fcListAdd(c, l, (void*)fcSha256OfText(c, fc8FromU16(c, p->source, p->length))); }
    return l;
}

/* ... with the toolchain `files` (what `forge cgen` and `forge native` build with) */
static FcLinked* fgLinkNative(FcCtx* c, const char* path, const char* preludePath, const char* storeRoot, bool strict, const FgOptions* o, FcNatives** registry) {
    return fgLinkNativeKind(c, path, preludePath, storeRoot, strict, o, registry, "files");
}

/* the generator of a program (the constructor of CppGenerator) */
static FgGen* fgGenNew(FcCtx* c, FcLinked* program, FcList* natives, const FgTarget* target) {
    FgGen* g = (FgGen*)fcAlloc(c, sizeof *g);
    g->c = c;
    g->tmp.scratch = fcScratchNewOwned(c);   /* (FG_TMP: blocks of its own, emptied after each chunk and each round; freed with the context) */
    g->tmp.scratchOn = true;
    g->program = program;
    g->natives = natives;
    g->target = target;
    g->units = fcListNew(c);
    fcListAdd(c, g->units, FC_UNITLESS);
#define FG_D(field) g->field = fcDictNew(c, FC_KEY_STR)
#define FG_P(field) g->field = fcDictNew(c, FC_KEY_PTR)
    FG_D(unitConverters); g->strings = fcListNew(c); FG_D(stringIndex); FG_D(globals); FG_D(sharedGlobals); FG_D(writtenGlobals); FG_D(promotedGlobals); FG_P(funcByProto); g->funcs = fcListNew(c);
    FG_D(specFuncs); FG_P(numberCopies); FG_D(lamGuesses); FG_D(copyCallSeen); FG_D(classes); g->classList = fcListNew(c); FG_D(dispatchers); FG_D(interfaceDispatchers); FG_D(operators); FG_D(isOfTypes);
    FG_D(hasMembers); FG_D(targIds); FG_D(targListIds); FG_D(arrUnitTArgs); FG_D(targOfs); FG_D(selectorPaths); FG_D(fieldNames); FG_D(foreachRaws); FG_D(staticFields); FG_D(varRef);
    g->excTypes = fcListNew(c); fcListAdd(c, g->excTypes, (void*)"Exception");
    g->enumList = fcListNew(c); FG_D(unitFactorCaches); FG_D(catchCallbacks); FG_D(refCallSites); FG_P(lambdaDefaults); FG_D(callTArgTexts); FG_D(classTArgTexts);
    g->objTypeNames = fcListNew(c); g->exactTArgs = fcListNew(c); g->knownCallResult = -1; FG_D(objTypeIndex); FG_D(narrowEligible); FG_P(layouts); FG_D(probeTargets); FG_D(varType); FG_D(fieldAddressTaken);
    FG_D(typeIsOfIds); FG_D(externDecls); FG_D(restrictedMethods); FG_D(restrictedFields); g->errorClasses = fcListNew(c); FG_D(pkgLocks); FG_D(arrClasses); FG_D(jsonReads);
    FG_D(lineFiles); FG_D(standardNativesWritten); FG_D(knownArrayElem); FG_D(needsDefaults); FG_D(nativeThunks); FG_D(packageNatives); g->packageImports = fcListNew(c);
    FG_P(cRet); FG_P(cAbiParams); FG_P(funcDebug); FG_D(dbgLines); FG_D(globalNames); FG_D(overloadSelectors); FG_D(exactCalls); FG_D(ovClassNames); FG_D(ovGenericTests); FG_D(rawType); FG_P(rawLayouts);
    FG_D(foreignClasses); FG_P(usedModules); FG_D(demandedClasses); FG_D(madeBy); FG_D(libDispatchers); FG_D(libFields); FG_D(libFieldAddresses);
    FG_D(externTables); FG_D(libraryClassTables); FG_D(sharedNatives); FG_D(hostImports); FG_D(hostArrays); FG_D(moduleOfSource); FG_D(modules);
    FG_D(literalClasses); FG_D(reflNativesUsed); FG_D(literalMembers); FG_P(literalChunks); FG_P(instImports); FG_D(bridgeCache); FG_P(jsonFields); FG_D(pointerFuncs); FG_P(rtNames); FG_P(rtIndex); FG_D(rtCands); FG_D(specCache); FG_D(condCache); FG_D(nativeImportOf); FG_P(decodedChunks);
#undef FG_D
#undef FG_P
    g->splitMode = -1;
    g->selfAliveAfter = -1;
    { const char* v = getenv("FIRE_TYPE_ASSERT"); g->typeAssert = v && streq0(v, "1"); }
    return g;
}

/* Whether the program becomes several units: from a text ("auto", "on", "off", ...; -1: none of them), from FIRE_SPLIT (-1: not set), what the toolchain can */
enum { FG_SPLIT_AUTO = 0, FG_SPLIT_ON = 1, FG_SPLIT_OFF = 2 };
static int fgSplitModeParse(const char* text) {
    char b[16];
    size_t n = 0;
    if (!text) return -1;
    while (*text == ' ' || *text == '\t' || *text == '\n' || *text == '\r') text++;
    while (*text && n + 1 < sizeof b) b[n++] = (char)tolower((unsigned char)*text++);
    while (n > 0 && (b[n - 1] == ' ' || b[n - 1] == '\t' || b[n - 1] == '\n' || b[n - 1] == '\r')) n--;
    b[n] = 0;
    if (*text) return -1;
    if (streq0(b, "auto") || !*b) return FG_SPLIT_AUTO;
    if (streq0(b, "on") || streq0(b, "true") || streq0(b, "1") || streq0(b, "yes")) return FG_SPLIT_ON;
    if (streq0(b, "off") || streq0(b, "false") || streq0(b, "0") || streq0(b, "no")) return FG_SPLIT_OFF;
    return -1;
}
static int fgSplitFromEnvironment(void) {
    const char* v = getenv("FIRE_SPLIT");
    if (!v || !*v) return -1;
    return fgSplitModeParse(v) == FG_SPLIT_OFF ? FG_SPLIT_OFF : FG_SPLIT_ON;
}
/* (msvc: `cl /c` per unit side by side, then cl links the objects - docs/spec/NATIVE_SPLIT.md 3. "Toolchains"; MinGW is the kind gcc) */
static bool fgSplitToolchainCan(const char* kind) { return kind && (streq0(kind, "gcc") || streq0(kind, "clang") || streq0(kind, "msvc") || streq0(kind, "tcc") || streq0(kind, "emscripten") || streq0(kind, "files")); }
static bool fgSplitAutoToolchain(const char* kind) { return kind && (streq0(kind, "gcc") || streq0(kind, "clang") || streq0(kind, "msvc") || streq0(kind, "emscripten")); }

/* fgGenerateSources: the program in C, its natives in C++ (NULL: none), the units of a split program (NULL: one file), with `stats` what the
 * generator made of each function (FgFuncStat*, NULL otherwise). split: FG_SPLIT_*, -1: null; toolchainKind: NULL: none */
/* (FgSources: gen/gen.h) */
/* The split mode of the generator of a program (gen.h: splitMode -1 null, 1 On, 2 Auto): FIRE_SPLIT goes before the configuration (split: FG_SPLIT_*, -1: null);
 * a toolchain that cannot build units and `--stats` stay one file; `auto` decides by the size of the C once it is made (docs/spec/NATIVE_SPLIT.md). */
static int fgSplitModeOf(int split, bool stats, const char* toolchainKind) {
    int env = fgSplitFromEnvironment(), mode = env >= 0 ? env : split >= 0 ? split : FG_SPLIT_OFF;
    if (mode != FG_SPLIT_OFF && !stats && (env == FG_SPLIT_ON ? !toolchainKind || fgSplitToolchainCan(toolchainKind)
            : mode == FG_SPLIT_ON ? fgSplitToolchainCan(toolchainKind) : fgSplitAutoToolchain(toolchainKind)))
        return mode == FG_SPLIT_ON ? 1 : 2;
    return -1;
}
static FgSources fgGenerateSources(FcCtx* c, FcLinked* program, FcList* natives, const FgTarget* target, int stripping, bool stats, int split, const char* toolchainKind, FcStore* store) {
    FgGen* g;
    FgSources r;
    const char* text;
    if (fgModulesFromEnvironment() && program->sourceModules) {
        /* (tests, ROADMAP 9 phase A: the same program from modules; a program that cannot be split - it declares a class a library declares too - is built whole) */
        volatile bool done = false;
        FgSources m;
        memset(&m, 0, sizeof m);
        FC_TRY(c) { m = GenerateModular(c, program, natives, target, stripping, store); done = true; }
        FC_CATCH(c) {
            if (!(c->err.kind == FC_ERR_NATIVE && fcStartsWith(c->err.message, "module '"))) fcRethrow(c);
            {
                const char* logFile = getenv("FIRE_MODULES_LOG");
                if (logFile && *logFile) { FILE* lf = fopen(logFile, "a"); if (lf) { fprintf(lf, "%s\n", c->err.message); fclose(lf); } }
            }
        } FC_END_TRY;
        if (done) return m;
    }
    g = fgGenNew(c, program, natives, target);
    g->strip = fgEffectiveStripping(program, stripping);
    g->collectStats = stats;
    /* (the units, docs/spec/NATIVE_SPLIT.md) */
    g->splitMode = fgSplitModeOf(split, stats, toolchainKind);
    g->store = store;
    CollectPackages(g, store);
    text = Run(g);
    r.program = g->splitUnits ? ((FgSplitUnit*)g->splitUnits->items[1])->text : text;
    r.natives = g->nativesCode;
    r.units = g->splitUnits;
    r.funcs = stats ? FuncStats(g) : NULL;
    return r;
}

#ifndef _WIN32
#include <dirent.h>
#endif
/* the files and folders below a folder, then the folder (the cache of a measurement) */
static void fgRemoveTree(FcCtx* c, const char* dir) {
#ifndef _WIN32
    DIR* d = opendir(dir);
    struct dirent* e;
    if (!d) { remove(dir); return; }
    while ((e = readdir(d)) != NULL) {
        const char* path;
        struct stat st;
        if (streq0(e->d_name, ".") || streq0(e->d_name, "..")) continue;
        path = fcFmt(c, "%s/%s", dir, e->d_name);
        if (lstat(path, &st) == 0 && S_ISDIR(st.st_mode)) fgRemoveTree(c, path);
        else remove(path);
    }
    closedir(d);
    rmdir(dir);
#else
    (void)c; (void)dir;
#endif
}
/* fgDumpModules: `cgen` with the library modules - `modules` (GenerateModular, one file), `static`/`shared` (GenerateStatic into an empty cache of
 * its own: the program, its natives, per library its C file and its interface, the log, the description for plugins); the keys name the generator "cgen" */
static void fgDumpModules(FcCtx* c, const char* linkage, FcLinked* linked, FcList* natives, const FgOptions* o, FcStore* store, FcBuf* out) {
    const char* identity;
    const char* cache;
    const char* tmp = getenv("TMPDIR");
    FgStaticPlan* plan = NULL;
    volatile bool failed = false;
    int i;
    if (streq0(linkage, "modules")) {
        FgSources s = GenerateModular(c, linked, natives, o->target, o->stripping, store);
        fcOut8(out, s.program);
        if (s.natives) { fcBufStr(out, "//==== fire_natives.cpp\n"); fcOut8(out, s.natives); }
        return;
    }
    identity = fgGeneratorIdentity;
    {
        char rnd[33];
        unsigned long long a = ((unsigned long long)rand() << 32) ^ (unsigned long long)rand() ^ (unsigned long long)(uintptr_t)out;
        snprintf(rnd, sizeof rnd, "%016llx%08x", a, (unsigned)getpid());
        cache = fcFmt(c, "%s/fire-cgen-cache-%s", tmp && *tmp ? tmp : "/tmp", rnd);
    }
    fgGeneratorIdentity = "cgen";
    FC_TRY(c) { plan = GenerateStatic(c, linked, natives, o->target, "cgen", o->stripping, cache, streq0(linkage, "shared"), false, -1, store); }
    FC_CATCH(c) { failed = true; } FC_END_TRY;
    fgGeneratorIdentity = identity;
    if (failed) { fgRemoveTree(c, cache); fcRethrow(c); }
    fcOut8(out, plan->programC);
    if (plan->natives) { fcBufStr(out, "//==== fire_natives.cpp\n"); fcOut8(out, plan->natives); }
    for (i = 0; i < plan->libraries->count; i++) {
        const FgStaticLibrary* l = (const FgStaticLibrary*)plan->libraries->items[i];
        FILE* f;
        fcBufFmt(out, "//==== library %s %s %s%s\n", l->module, l->libraryName, l->key, l->cached ? " cached" : "");
        if ((f = fopen(l->cFile, "rb")) != NULL) { char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) fcBufPut(out, b, n); fclose(f); }
        fcBufFmt(out, "//==== interface %s\n", l->module);
        if ((f = fopen(fcFmt(c, "%s.new", l->interfaceFile), "rb")) != NULL) { char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) fcBufPut(out, b, n); fclose(f); fcBufChar(out, '\n'); }
    }
    fcBufStr(out, "//==== log\n");
    fcOut8(out, plan->log);
    if (plan->host) { fcBufStr(out, "//==== host\n"); fcOut8(out, fgHostInfoJson(c, plan->host)); fcBufChar(out, '\n'); }
    fgRemoveTree(c, cache);
}

/* fgDumpPlugin: `cgen plugin|pluginhost` - GeneratePlugin into an empty cache of its own, the plugin named after the file: its C, its natives in C++,
 * the interfaces of the modules it needs and the log; `pluginhost` first the program with linkage "shared" into that cache, then the plugin for it */
static void fgDumpPlugin(FcCtx* c, bool withHost, const char* path, FcLinked* linked, FcList* natives, const FgOptions* o, FcStore* store, FcBuf* out) {
    const char* identity = fgGeneratorIdentity;
    const char* tmp = getenv("TMPDIR");
    const char* cache;
    const char* name = fcBaseName(path);
    const char* dot = strrchr(name, '.');
    FgPluginPlan* volatile plan = NULL;
    volatile bool failed = false;
    int i;
    if (dot && dot != name) name = fcStrN(c, name, (size_t)(dot - name));
    {
        char rnd[33];
        unsigned long long a = ((unsigned long long)rand() << 32) ^ (unsigned long long)rand() ^ (unsigned long long)(uintptr_t)out;
        snprintf(rnd, sizeof rnd, "%016llx%08x", a, (unsigned)getpid());
        cache = fcFmt(c, "%s/fire-cgen-cache-%s", tmp && *tmp ? tmp : "/tmp", rnd);
    }
    fgGeneratorIdentity = "cgen";
    FC_TRY(c) {
        FgPluginHostInfo* host = NULL;
        if (withHost) {
            host = GenerateStatic(c, linked, natives, o->target, "cgen", o->stripping, cache, true, false, -1, store)->host;
            fcBufStr(out, "//==== host\n");
            if (host) fcOut8(out, fgHostInfoJson(c, host));
            fcBufChar(out, '\n');
        }
        plan = GeneratePlugin(c, linked, natives, o->target, name, host, o->stripping, "cgen", cache, store);
    } FC_CATCH(c) { failed = true; } FC_END_TRY;
    fgGeneratorIdentity = identity;
    fgRemoveTree(c, cache);
    if (failed) fcRethrow(c);
    fcOut8(out, plan->c);
    if (plan->natives) { fcBufStr(out, "//==== fire_plugin_natives.cpp\n"); fcOut8(out, plan->natives); }
    fcBufStr(out, "//==== deps\n");
    for (i = 0; i < plan->deps->count; i++) { const FgModuleDep* d = (const FgModuleDep*)plan->deps->items[i]; fcBufFmt(out, "%s %s\n", d->module, d->abi); }
    fcBufStr(out, "//==== log\n");
    fcOut8(out, plan->log);
}

/* `cgen:<options>` of one file: what fgDumpNative writes */
static void fgDumpNative(FcCtx* c, const char* options, const char* path, const char* prelude, const char* storeRoot, FcBuf* out) {
    FgOptions o;
    FcList* words = fgSplit(c, options, '+');
    FcLinked* linked;
    FcNatives* registry;
    FgSources s;
    FcStore store;
    const char* linkage = NULL;
    bool plugin;
    int i;
    memset(&o, 0, sizeof o);
    o.target = fgHostTarget();
    o.mode = -1; o.stripping = -1; o.optimize = -1;
    for (i = 0; i < words->count; i++) {
        const char* w = (const char*)words->items[i];
        if (!*w || streq0(w, "default")) continue;
        if (streq0(w, "debug")) o.mode = 0;
        else if (streq0(w, "release")) o.mode = 1;
        else if (streq0(w, "performance")) o.mode = 2;
        else if (streq0(w, "split")) o.split = true;
        else if (streq0(w, "speed")) o.optimize = 0;
        else if (streq0(w, "size")) o.optimize = 1;
        else if (streq0(w, "i16")) o.intWidth = 16;
        else if (streq0(w, "i32")) o.intWidth = 32;
        else if (streq0(w, "f32")) o.floatWidth = 32;
        else if (streq0(w, "modules") || streq0(w, "static") || streq0(w, "shared") || streq0(w, "plugin") || streq0(w, "pluginhost")) linkage = w;
        else if (fcStartsWith(w, "strip")) o.stripping = atoi(w + 5);
        else if (fcStartsWith(w, "t:")) { o.target = fgTargetNamed(w + 2); if (!o.target) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "unknown target %s", w + 2)); }
        else fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "unknown option %s", w));
    }
    plugin = linkage && (streq0(linkage, "plugin") || streq0(linkage, "pluginhost"));
    fcLinkClassMeta = plugin;
    FC_TRY(c) { linked = fgLinkNative(c, path, prelude, storeRoot, fcStrictTag(path), &o, &registry); }
    FC_CATCH(c) { fcLinkClassMeta = false; fcRethrow(c); } FC_END_TRY;
    fcLinkClassMeta = false;
    memset(&store, 0, sizeof store);
    store.root = storeRoot;
    if (plugin) { fgDumpPlugin(c, streq0(linkage, "pluginhost"), path, linked, registry->names, &o, &store, out); return; }
    if (linkage) { fgDumpModules(c, linkage, linked, registry->names, &o, &store, out); return; }
    s = fgGenerateSources(c, linked, registry->names, o.target, o.stripping, false, o.split ? FG_SPLIT_ON : FG_SPLIT_AUTO, "files", &store);
    fcOut8(out, s.program);
    if (s.natives) { fcBufStr(out, "//==== fire_natives.cpp\n"); fcOut8(out, s.natives); }
    if (s.units)
        for (i = 0; i < s.units->count; i++) {
            FgSplitUnit* u = (FgSplitUnit*)s.units->items[i];
            fcBufFmt(out, "//==== %s %s %" PRId64 "\n", u->name, fgSplitUnitKindNames[u->kind], u->cost);
            fgSplitUnitAppend(u, out);
        }
}
