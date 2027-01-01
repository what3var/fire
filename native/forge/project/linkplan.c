/* native/forge/project/linkplan.c - the linker with a project: the steps of linker.c with a
 * build plan - the symbols of `#if` with the project's defines, the project's settings before the tags of the sources (the widths, the
 * type checking), the files of the project named relative to it, `#import` of the libraries of the project
 * (or the hint which one is meant), the C++ natives of the projects in the overlay of the store, a
 * library as its own import, the check of the package references and of a library without an entry point - for the engine `vm`
 * (no target) and for a native build for a target. A single file has a linker of its own (linker.c, gen/native.c): this one is
 * the same steps with the plan, written once more. */

typedef struct PjLinker {
    FcLinker L;                 /* (first: the directives of linker.c take it) */
    PjPlan* plan;
    FcList* projectImports;     /* the libraries of the project a source imports */
    const char* ownImport;      /* a library: its own import name */
    FcDict* ownBuiltIn;         /* the keys whose prelude is the program's own */
} PjLinker;

/* NamespaceOf: the import name, none for a standard library */
static FcList* svFindImportNames(FcCtx* c, const uint16_t* s, int n);   /* (serve_index.c: svFindImportNames) */
/* pjModuleDependencies with a plan: a library of the project needs the libraries it requires and those its sources import (else fcWithDependencies) */
static FcDict* pjModuleDependencies(FcLinker* L, const PjPlan* plan, FcList* processed) {
    FcCtx* c = L->c;
    FcDict* deps = fcDictNew(c, FC_KEY_STR);
    FcList* modules = fcListNew(c);
    int i, k, m;
    for (i = 1; i < processed->count; i++) {
        const char* mod = ((FcProcessed*)processed->items[i])->module;
        if (mod && !fcListHasStr(modules, mod)) fcListAdd(c, modules, (void*)mod);
    }
    for (i = 0; i < modules->count; i++) {
        const char* module = (const char*)modules->items[i];
        FcList* needs = fcListNew(c);
        FcList* kept = fcListNew(c);
        const PjLibrary* library = pjPlanLibrary(plan, module);
#define PJ_NEED(key) do { const char* k_ = (key); if (!streq0(k_, module) && !fcListHasStr(needs, k_)) fcListAdd(c, needs, (void*)k_); } while (0)
        if (library) {
            for (k = 0; library->requires && k < library->requires->count; k++) { const PjLibrary* lib = pjPlanLibrary(plan, (const char*)library->requires->items[k]); if (lib) PJ_NEED(lib->importName); }
            for (k = 0; k < library->sources->count; k++) {
                const PjSource* s = (const PjSource*)library->sources->items[k];
                FcU16 u = {0};
                FcList* names;
                fcU16FromFc8(s->text, &u);
                names = svFindImportNames(c, u.p, u.len);
                fcU16Free(&u);
                for (m = 0; m < names->count; m++) {
                    const char* name = (const char*)names->items[m];
                    const PjLibrary* lib = pjPlanLibrary(plan, name);
                    FcList* keys = fcListNew(c);
                    int j;
                    if (lib) { PJ_NEED(lib->importName); continue; }
                    FC_TRY(c) { fcWithDependencies(L, fcParseImportName(L, name), fcDictNew(c, FC_KEY_STR), keys); }
                    FC_CATCH(c) { } FC_END_TRY;
                    for (j = 0; j < keys->count; j++) PJ_NEED((const char*)keys->items[j]);
                }
            }
        } else {
            FcList* keys = fcListNew(c);
            FC_TRY(c) { fcWithDependencies(L, module, fcDictNew(c, FC_KEY_STR), keys); }
            FC_CATCH(c) { } FC_END_TRY;
            for (k = 0; k < keys->count; k++) PJ_NEED((const char*)keys->items[k]);
        }
#undef PJ_NEED
        for (k = 0; k < needs->count; k++) if (fcListHasStr(modules, (const char*)needs->items[k])) fcListAdd(c, kept, needs->items[k]);
        fcDictPut(deps, module, kept);
    }
    return deps;
}
static const char* pjLibraryNamespace(const PjLibrary* lib) { return lib->project->project->standard ? NULL : lib->importName; }
/* the key in the store of the native part of a project */
static const char* pjOverlayKey(FcCtx* c, const char* importName) { return fcFmt(c, "pkg:%s", pjLower(c, importName)); }
/* pjUnknownHint */
static const char* pjUnknownHint(FcCtx* c, const PjPlan* plan, const char* name) {
    FcList* names = fcListNew(c);
    FcDict* seen = fcDictNew(c, FC_KEY_STR);
    int i;
    if (!plan || plan->libraries->count == 0) return NULL;
    for (i = 0; i < plan->libraries->count; i++) {
        const PjLibrary* l = (const PjLibrary*)plan->libraries->items[i];
        if (!fcSetAdd(seen, pjLower(c, l->importName))) continue;
        if (pjIEq(l->project->project->name, name)) return fcFmt(c, "The library '%s' is imported as `#import \"%s\"` (its 'import').", l->project->project->name, l->importName);
    }
    for (i = 0; i < plan->libraries->count; i++) {
        const PjLibrary* l = (const PjLibrary*)plan->libraries->items[i];
        const char* q = fcFmt(c, "\"%s\"", l->importName);
        bool have = false;
        int k;
        for (k = 0; k < names->count; k++) if (pjIEq((const char*)names->items[k], q)) have = true;
        if (!have) fcListAdd(c, names, (void*)q);
    }
    pjStableSort(names, pjCmpIgnoreCaseQ);
    return fcFmt(c, "The libraries the project references are imported as: %s.", fgJoin(c, names, ", "));
}
/* the import directive with a plan, the other directives as linker.c has them */
static void pjLinkDirective(FcCtx* c, void* state, const char* name, FcList* args, int line, FcList* importNamespaces) {
    PjLinker* P = (PjLinker*)state;
    FcLinker* L = &P->L;
    FcToken* arg = args->count > 0 ? (FcToken*)args->items[0] : NULL;
    if (streq0(name, "import")) {
        const char* importName;
        PjLibrary* lib;
        FcList* keys;
        FcPkgImport* pi;
        int i;
        if (arg->type != TT_StringLiteral) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, "Wrong arguments for the 'import' directive.");
        importName = arg->stringValue;
        if (P->ownImport && pjIEq(importName, P->ownImport)) return;
        if ((lib = pjPlanLibrary(P->plan, importName)) != NULL) {
            /* TryImport: the C++ of the library comes with it; its names are found by the short name in this file too */
            const char* ns;
            if (lib->native) fcSetAdd(&L->nativeImports, pjOverlayKey(c, lib->importName));
            if (!pjListHasIgnoreCase(P->projectImports, lib->importName)) fcListAdd(c, P->projectImports, (void*)lib->importName);
            if ((ns = pjLibraryNamespace(lib)) != NULL && !fcListHasStr(importNamespaces, ns)) fcListAdd(c, importNamespaces, (void*)ns);
            return;
        }
        /* ImportKeys: an unknown one throws, its message with UnknownHint */
        keys = fcListNew(c);
        FC_TRY(c) {
            fcWithDependencies(L, fcParseImportName(L, importName), fcDictNew(c, FC_KEY_STR), keys);
        } FC_CATCH(c) {
            const char* hint = c->err.kind == FC_ERR_PRE ? pjUnknownHint(c, P->plan, importName) : NULL;
            if (hint) fcThrow(c, FC_ERR_PRE, 0, 0, NULL, fcFmt(c, "%s %s", c->err.message, hint));
            fcRethrow(c);
        } FC_END_TRY;
        for (i = 0; i < keys->count; i++) fcSetAdd(&L->nativeImports, keys->items[i]);
        fcDriverNoteImport(L, importName);
        pi = fcStoreFindImport(c, &L->store, importName);
        if (pi && !pi->standard && pi->prelude && pi->prelude[0] && !fcListHasStr(importNamespaces, pi->name)) fcListAdd(c, importNamespaces, (void*)pi->name);
        return;
    }
    fcLinkerDirective(c, &P->L, name, args, line, importNamespaces);
}
/* One native part of the plan as a package import: the package it stands for (also `forge serve`, serve_diag.c) */
static FcPkgImport* pjOverlayImport(FcCtx* c, const PjNativePart* part, const char* version, bool debug) {
    FcPkgImport* pi = (FcPkgImport*)fcAlloc(c, sizeof *pi);
    int k;
    pi->name = part->importName;
    pi->requires = fcListNew(c);
    pi->hasNative = true;
    pi->functions = fcListNew(c);
    pi->returns = fcListNew(c);
    pi->hosts = fcListNew(c);
    pi->capabilities = fcListNew(c);
    for (k = 0; k < part->native->m.functions->count; k++) {
        const FgPkgFn* fn = (const FgPkgFn*)part->native->m.functions->items[k];
        fcListAdd(c, pi->functions, (void*)fn->name);
        fcListAdd(c, pi->returns, (void*)fn->returns);
        fcListAdd(c, pi->hosts, FC_IVAL(fn->host));
        fcListAdd(c, pi->capabilities, (void*)(fn->capability ? fn->capability : part->native->m.capability ? part->native->m.capability : "unknown"));
    }
    pi->dir = part->directory;
    pi->packageName = fcFmt(c, "project:%s", part->projectName);
    pi->packageVersion = version;
    pi->overlay = true;
    pi->overlayNative = &part->native->m;
    pi->overlayBuildDir = pjNativesFolder(c, part->directory, pjBuildTag(c, debug ? "debug" : NULL, NULL, NULL));
    pi->overlayFile = part->projectFile;
    return pi;
}
/* the overlay of the store: the native parts of the plan stand for packages that are not installed (before the installed ones). mode: of the build, -1: that of
 * the project - it decides the folder their libraries for the VM are in */
static void pjOverlayRegister(FcCtx* c, FcStore* store, const PjPlan* plan, int mode) {
    bool debug = mode >= 0 ? mode == 0 : plan->settings->mode && pjIEq(plan->settings->mode, "debug");
    FcList* parts = pjNativeParts(c, plan);
    FcList* merged = fcListNew(c);
    int i;
    if (!store->loaded) fcStoreLoad(c, store);
    for (i = 0; i < parts->count; i++) fcListAdd(c, merged, pjOverlayImport(c, (const PjNativePart*)parts->items[i], pjPackageVersion(c, plan->settings->version), debug));
    for (i = 0; i < store->imports->count; i++) fcListAdd(c, merged, store->imports->items[i]);
    store->imports = merged;
}
/* fcInsertPreludes with the keys that are the program's own (`own`: their prelude is not inserted) */
static int pjInsertPreludes(PjLinker* P, FcList* processed) {
    FcLinker* L = &P->L;
    FcCtx* c = L->c;
    int inserted = 0, i;
    FcList* keys = fcListNew(c);
#define PJ_WANTS(k) (!fcDictHas(P->ownBuiltIn, k))
    if (fcDictHas(&L->nativeImports, "graphics")) { if (PJ_WANTS("graphics")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "graphics")); inserted++; } fcRegisterBridge(L, FC_BRIDGE_graphics); }
    if (fcDictHas(&L->nativeImports, "windows")) { if (PJ_WANTS("windows")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "windows")); inserted++; } fcRegisterBridge(L, FC_BRIDGE_windows); }
    if (fcDictHas(&L->nativeImports, "ui") && PJ_WANTS("ui")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "ui")); inserted++; }
    if (fcDictHas(&L->nativeImports, "linq") && PJ_WANTS("linq")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "linq")); inserted++; }
    if (fcDictHas(&L->nativeImports, "reflection")) { if (PJ_WANTS("reflection")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "reflection")); inserted++; } fcRegisterBridge(L, FC_BRIDGE_reflection); }
    FC_DICT_EACH(&L->nativeImports, e) if (fcStartsWith((const char*)e->key, "pkg:")) fcListAdd(c, keys, (void*)e->key);
    if (keys->count > 1) qsort(keys->items, (size_t)keys->count, sizeof(void*), fcCmpOrdinal);
    for (i = 0; i < keys->count; i++) {
        const char* key = (const char*)keys->items[i];
        FcPkgImport* pi = fcStoreFindKey(c, &L->store, key);
        int f;
        if (!pi) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, fcFmt(c, "The import '%s' belongs to a package that is not installed.", key + 4));
        if (PJ_WANTS(key) && pi->prelude && pi->prelude[0]) { fcListInsert(c, processed, 1, fcPreludeOf(L, pi, key)); inserted++; }
        for (f = 0; f < pi->functions->count; f++) fcRegisterNative(L, (const char*)pi->functions->items[f]);
    }
#undef PJ_WANTS
    return inserted;
}
/* a text (fc8) of a folder preprocessed */
static FcProcessed* pjPreprocessText(FcCtx* c, const char* text, const char* folder) {
    FcU16 u = {0};
    uint16_t* copy;
    FcProcessed* p;
    fcU16FromFc8(text, &u);
    copy = (uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(u.len + 1));
    if (u.len) memcpy(copy, u.p, sizeof(uint16_t) * (size_t)u.len);
    p = fcPreprocess(c, copy, u.len, folder);
    fcU16Free(&u);
    return p;
}
/* pjIsDeclaration */
static bool pjIsDeclaration(const FcStmt* s) {
    switch (s->kind) {
        case SK_ClassDecl: case SK_InterfaceDecl: case SK_EnumDecl: case SK_ExternDecl: case SK_ClassExtensionDecl: case SK_NamespaceDecl: case SK_MethodDecl:
        case SK_NoOpStmt: case SK_NoShadowDirective: case SK_GlobalJobsDirective: case SK_StackTraceDirective: case SK_TypeCheckDirective: case SK_TimeoutDirective:
        case SK_EndWaitDirective:
            return true;
        default: return false;
    }
}
/* compares two versions that parse (SemVer: a version with a pre-release part is before the one without) */
static int pjVersionCompare(FcCtx* c, const char* a, const char* b) {
    const char* ta = pjTrim(c, a);
    const char* tb = pjTrim(c, b);
    const char* da = strchr(ta, '-');
    const char* db = strchr(tb, '-');
    FcList* pa = fgSplit(c, da ? fcStrN(c, ta, (size_t)(da - ta)) : ta, '.');
    FcList* pb = fgSplit(c, db ? fcStrN(c, tb, (size_t)(db - tb)) : tb, '.');
    const char* sa = da ? da + 1 : "";
    const char* sb = db ? db + 1 : "";
    int n = pa->count > pb->count ? pa->count : pb->count, i;
    for (i = 0; i < n; i++) {
        int x = i < pa->count ? atoi(pjTrim(c, (const char*)pa->items[i])) : 0, y = i < pb->count ? atoi(pjTrim(c, (const char*)pb->items[i])) : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    if (streq0(sa, sb)) return 0;
    if (!*sa) return 1;
    if (!*sb) return -1;
    return strcmp(sa, sb) < 0 ? -1 : 1;
}

/* ---- a reference `github:owner/repo[@ref][#name]`:
 * the package the lock file of the store (ember-lock.json, written by `ember install github:...`) says came from that repository. forge only
 * reads the lock file; installing from GitHub (the network) is ember's. ---- */
static bool pjGhChars(const char* s, size_t n, const char* extra) {
    size_t i;
    for (i = 0; i < n; i++) if (!(isalnum((unsigned char)s[i]) && (unsigned char)s[i] < 0x80) && !strchr(extra, s[i])) return false;
    return true;
}
/* GitHubSpec.TryParse: the repository `owner/repo` (".git" taken off), NULL when the spec names none */
static const char* pjGitHubRepository(FcCtx* c, const char* spec) {
    const char* rest = pjTrim(c, spec + 7);
    const char* hash = strchr(rest, '#');
    const char* at;
    const char* slash;
    const char* owner;
    const char* repo;
    const char* ref = NULL;
    size_t on, rn;
    if (hash) { if (!pkIsName(hash + 1)) return NULL; rest = fcStrN(c, rest, (size_t)(hash - rest)); }
    if ((at = strchr(rest, '@')) != NULL) { ref = at + 1; rest = fcStrN(c, rest, (size_t)(at - rest)); }
    slash = strchr(rest, '/');
    if (!slash || strchr(slash + 1, '/')) return NULL;
    owner = fcStrN(c, rest, (size_t)(slash - rest)); repo = slash + 1;
    on = strlen(owner); rn = strlen(repo);
    /* ^[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})$, ^[A-Za-z0-9._-]{1,100}$ */
    if (on < 1 || on > 39 || !pjGhChars(owner, 1, "") || !pjGhChars(owner, on, "-")) return NULL;
    if (rn < 1 || rn > 100 || !pjGhChars(repo, rn, "._-") || streq0(repo, ".") || streq0(repo, "..")) return NULL;
    if (rn > 4 && fcAsciiIEq(repo + rn - 4, ".git")) repo = fcStrN(c, repo, rn - 4);
    /* ^[A-Za-z0-9._+-][A-Za-z0-9._/+-]{0,199}$, without "..", "//" or a "/" at the end */
    if (ref) {
        size_t n = strlen(ref);
        if (n < 1 || n > 200 || !pjGhChars(ref, 1, "._+-") || !pjGhChars(ref, n, "._/+-") || strstr(ref, "..") || strstr(ref, "//") || ref[n - 1] == '/') return NULL;
    }
    return fcFmt(c, "%s/%s", owner, repo);
}
/* PackageLock.Load + ForRepository: the name of the package of that repository; NULL - none, or a lock file that cannot be read (FindBySpec: not installed) */
static const char* pjLockedPackage(FcCtx* c, const char* storeRoot, const char* repository) {
    FcJson* lock = nbReadJsonLenient(c, nbCombine(c, storeRoot, "ember-lock.json"));
    FcJson* format;
    FcJson* entries;
    int i;
    if (!lock || lock->kind != FJ_OBJ) return NULL;
    if ((format = fcJsonGet(lock, "format")) != NULL && (format->kind != FJ_NUM || format->n > 1)) return NULL;
    if (!(entries = fcJsonGet(lock, "github")) || entries->kind == FJ_NULL) return NULL;
    if (entries->kind != FJ_ARR) return NULL;
    for (i = 0; i < entries->items->count; i++) {
        FcJson* e = (FcJson*)entries->items->items[i];
        const char* r = e && e->kind == FJ_OBJ ? fcJsonStr(e, "repository") : NULL;
        if (r && pjIEq(r, repository)) return fcJsonStr(e, "package") ? fcJsonStr(e, "package") : "";
    }
    return NULL;
}

/* ---- the sources of installed packages for the markup (docs/ROADMAP_FXML.md phase 7) ----
 * `<g:Gauge>` names a `[Markup]` class of a package that is not of the ui family (those come from the sources of the packages: markupderive.c): the classes of an
 * installed package are in the prelude files of its imports. A project hands them to Bind next to its own sources (the packages it references, and those of the libraries it
 * needs, with the imports they require). The store is read once (until its folder changes), the texts once (until the file changes): serve asks for them with every request. */
typedef struct PjPkgText { char* path; int64_t stamp; FcU16 text; } PjPkgText;
static PjPkgText* pjPkgTexts;
static int pjPkgTextCount, pjPkgTextCap;
static FcCtx* pjStoreCtx;
static FcStore pjStoreCached;
static int64_t pjStoreStamp;
static int64_t pjFileStamp(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return (int64_t)st.st_mtime * 4099 + (int64_t)st.st_size;
}
static const FcU16* pjPkgText(const char* path) {
    int64_t stamp = pjFileStamp(path);
    int i;
    PjPkgText* t;
    if (stamp < 0) return NULL;
    for (i = 0; i < pjPkgTextCount; i++)
        if (strcmp(pjPkgTexts[i].path, path) == 0) {
            if (pjPkgTexts[i].stamp == stamp) return &pjPkgTexts[i].text;
            fcU16Free(&pjPkgTexts[i].text);
            memset(&pjPkgTexts[i].text, 0, sizeof pjPkgTexts[i].text);
            if (!fcReadText(path, &pjPkgTexts[i].text)) return NULL;
            pjPkgTexts[i].stamp = stamp;
            return &pjPkgTexts[i].text;
        }
    if (pjPkgTextCount == pjPkgTextCap) { pjPkgTextCap = pjPkgTextCap ? pjPkgTextCap * 2 : 8; pjPkgTexts = (PjPkgText*)realloc(pjPkgTexts, sizeof(PjPkgText) * (size_t)pjPkgTextCap); }
    t = &pjPkgTexts[pjPkgTextCount];
    memset(t, 0, sizeof *t);
    if (!fcReadText(path, &t->text)) return NULL;
    t->path = strdup(path);
    t->stamp = stamp;
    pjPkgTextCount++;
    return &t->text;
}
static const FcStore* pjSourcesStore(const char* root) {
    int64_t stamp = pjFileStamp(root);
    if (stamp < 0) return NULL;
    if (!pjStoreCtx || stamp != pjStoreStamp || !pjStoreCached.root || strcmp(pjStoreCached.root, root) != 0) {
        if (pjStoreCtx) { fcCtxFree(pjStoreCtx); free(pjStoreCtx); }
        pjStoreCtx = (FcCtx*)malloc(sizeof *pjStoreCtx);
        fcCtxInit(pjStoreCtx);
        memset(&pjStoreCached, 0, sizeof pjStoreCached);
        pjStoreCached.root = fcStr(pjStoreCtx, root);
        pjStoreStamp = stamp;
        fcStoreLoad(pjStoreCtx, &pjStoreCached);
    }
    return &pjStoreCached;
}
/* `specs`: the references of a project (`name`, `name@version`, `github:owner/repo`); `sources` (FmdSource*) gets the preludes of their imports that are no standard package's, and of the imports those require */
static void pjPackageSources(FcCtx* c, FcList* sources, const FcList* specs, const char* storeRoot) {
    const FcStore* store;
    FcList* wanted = fcListNew(c);   /* the import names to add: first those of the packages, then what they require */
    FcList* added = fcListNew(c);
    int i, m, q;
    if (!storeRoot || !specs || !(store = pjSourcesStore(storeRoot))) return;
    for (i = 0; i < specs->count; i++) {
        const char* name = (const char*)specs->items[i];
        const char* at = strchr(name, '@');
        if (strlen(name) >= 7 && pjIEq(fcStrN(c, name, 7), "github:")) {
            const char* repository = pjGitHubRepository(c, name);
            name = repository ? pjLockedPackage(c, storeRoot, repository) : NULL;
        } else if (at && at > name) name = fcStrN(c, name, (size_t)(at - name));
        if (!name) continue;
        for (m = 0; m < store->imports->count; m++) {
            const FcPkgImport* pi = (const FcPkgImport*)store->imports->items[m];
            if (pi->packageName && pjIEq(pi->packageName, name)) fcListAdd(c, wanted, (void*)pi->name);
        }
    }
    for (q = 0; q < wanted->count; q++)
        for (m = 0; m < store->imports->count; m++) {
            const FcPkgImport* pi = (const FcPkgImport*)store->imports->items[m];
            const FcU16* text;
            const char* path;
            FmdSource* src;
            int r;
            if (!pjIEq(pi->name, (const char*)wanted->items[q]) || pi->standard || !pi->prelude || !pi->dir) continue;
            path = fcFmt(c, "%s/%s", pi->dir, pi->prelude);
            for (r = 0; r < added->count; r++) if (strcmp((const char*)added->items[r], path) == 0) break;
            if (r < added->count) continue;
            fcListAdd(c, added, (void*)path);
            for (r = 0; r < pi->requires->count; r++) fcListAdd(c, wanted, pi->requires->items[r]);
            if (!(text = pjPkgText(path))) continue;
            src = (FmdSource*)fcAlloc(c, sizeof *src);
            src->path = path;
            src->text = text->p;
            src->len = text->len;
            fcListAdd(c, sources, src);
        }
}

/* What a link with a plan is asked for: the engine `vm` (target NULL) or `native` for a target (FgOptions of gen/native.c) */
typedef struct PjLinkIn {
    PjPlan* plan;
    const char* prelude; const char* storeRoot;
    const FgOptions* o;          /* NULL: the VM, no target */
    const char* toolchainKind;   /* the symbol of the toolchain (a native build) */
    int modeOverride;            /* -1: none (the VM; a native build takes o->mode) */
    int floatWidthOverride;      /* 0: none */
    int intWidthOverride;        /* 0: none (-i; a native build takes o->intWidth) */
    FcStore** storeOut;          /* gets the store of the link, with the overlay of the plan (the engine vm: the libraries of its packages, build/cvm.c); NULL: not wanted */
} PjLinkIn;

/* a code of settings.noWarn that no warning has: E2025 at its line in the project file (one of the solution: the project file without a line) */
static FcDiagnostic* pjNoWarnProblem(FcCtx* c, const char* projectFile, const char* code) {
    const char* text = pjReadAllText(c, projectFile);
    const char* at = text ? strstr(text, "\"noWarn\"") : NULL;
    int line = 0;
    if (at) at = strstr(at, fcFmt(c, "\"%s\"", code));
    if (at) for (line = 1; text < at; text++) if (*text == '\n') line++;
    return fcDiagNew(c, line, fcNoWarnMessage(c, "settings.noWarn", code), FC_SEV_WARNING, "E2025", projectFile, 0);
}
static void pjNoWarnCheck(FcCtx* c, const PjPlan* plan) {
    int i;
    if (!c->collecting || plan->files || !plan->project || !plan->settings->noWarn) return;
    for (i = 0; i < plan->settings->noWarn->count; i++) {
        const char* code = (const char*)plan->settings->noWarn->items[i];
        if (!fcIsWarningCode(fcWarningCodeOf(c, code))) fcCollect(c, pjNoWarnProblem(c, plan->project->project->filePath, code));
    }
}
/* -i of a command whose links take no width of their own (publish: every link of the process) - 0: none */
static int pjProcessIntWidth;
/* The plan linked: the linked program; `registry` gets the registry of the natives (the generator's names) */
static FcLinked* pjLink(FcCtx* c, const PjLinkIn* in, FcNatives** registry) {
    PjLinker* P = (PjLinker*)fcAlloc(c, sizeof *P);
    FcLinker* L = &P->L;
    PjPlan* plan = in->plan;
    const FgTarget* t = in->o ? in->o->target : NULL;
    FcList* processed = fcListNew(c);
    FcList* defines = fcListNew(c);
    FcList* libraryFiles = fcListNew(c);   /* FcProcessed* */
    FcList* libraryPaths = fcListNew(c);
    FcProcessed** arr;
    FcList* program;
    FcList* sourceModules;
    FcResolveResult* resolved;
    FcCompiled* compiled;
    FcLinked* linked;
    FcDict* notSerializable;
    FcDict* done = fcDictNew(c, FC_KEY_STR);
    const uint16_t* src;
    int len, firstUserSource = 1, i, k, total, intWidth, floatWidth, intOverride = in->o ? in->o->intWidth : in->intWidthOverride, floatOverride = in->o ? in->o->floatWidth : in->floatWidthOverride;
    if (!intOverride) intOverride = pjProcessIntWidth;
    bool strict = plan->settings->typeChecking && pjIEq(plan->settings->typeChecking, "strict");
    L->c = c;
    L->store.root = in->storeRoot;
    L->directiveIntWidth = L->directiveFloatWidth = FC_NULL_INT;
    L->directiveArrayWidth = 0;
    fcDictInit(c, &L->nativeImports, FC_KEY_STR);
    fcDictInit(c, &L->natives, FC_KEY_STR);
    fcNativesInit(c, &L->registry);
    L->executionMode = 1;
    P->plan = plan;
    P->projectImports = fcListNew(c);
    P->ownBuiltIn = fcDictNew(c, FC_KEY_STR);
#define FIRE_NATIVE(index, name) fcRegisterNative(L, name);
#include "../../tables/natives.def"
#undef FIRE_NATIVE
    fcSetAdd(&L->nativeImports, "print");
    /* the symbols of `#if`: of the target, the engine and the widths, the defines and the toolchain */
    if (plan->settings->defines) for (i = 0; i < plan->settings->defines->count; i++) if (!fcListHasStr(defines, (const char*)plan->settings->defines->items[i])) fcListAdd(c, defines, plan->settings->defines->items[i]);
    /* "windowClass": "instance" - the symbol windowclass_instance: Window.DefaultClass of the package windows is the program's name and two random
     * numbers, so the windows of two instances are not grouped (docs/ui/windows.md) */
    if (plan->settings->windowClass && streq0(pjLower(c, plan->settings->windowClass), "instance")) fcListAdd(c, defines, (void*)"windowclass_instance");
    if (t) {
        for (i = 0; i < t->symbolCount; i++) fcSymbolsAdd(c, c->symbols, t->symbols[i]);
        fcSymbolsAdd(c, c->symbols, "native");
        if ((floatOverride ? floatOverride : t->floatWidth) == 32) fcSymbolsAdd(c, c->symbols, "float32");
        if ((intOverride ? intOverride : t->intWidth) == 32) fcSymbolsAdd(c, c->symbols, "int32");
        if ((intOverride ? intOverride : t->intWidth) == 16) fcSymbolsAdd(c, c->symbols, "int16");
        fcSymbolsAdd(c, c->symbols, fcFmt(c, "word%d", t->wordWidth));
    } else {
        fcSymbolsForHost(c, c->symbols);
        if (floatOverride == 32) fcSymbolsAdd(c, c->symbols, "float32");
        if (intOverride == 32) fcSymbolsAdd(c, c->symbols, "int32");
        if (intOverride == 16) fcSymbolsAdd(c, c->symbols, "int16");
    }
    for (i = 0; i < defines->count; i++) if (!pjIsWhite((const char*)defines->items[i])) fcSymbolsAdd(c, c->symbols, pjTrim(c, (const char*)defines->items[i]));
    if (in->toolchainKind && *fgTrim(c, in->toolchainKind)) fcSymbolsAdd(c, c->symbols, fgTrim(c, in->toolchainKind));
    /* the C++ natives of the project and its libraries are found like those of installed packages */
    pjOverlayRegister(c, &L->store, plan, in->o ? in->o->mode : in->modeOverride);
    if (plan->native) fcSetAdd(&L->nativeImports, pjOverlayKey(c, plan->native->importName));
    /* a library is its own import (a standard library of an import the compiler knows: the natives of the VM, without the installed prelude) */
    P->ownImport = plan->project->project->type == PJ_LIBRARY ? pjImportName(c, plan->project->project) : NULL;
    if (P->ownImport) {
        const char* lower = pjLower(c, P->ownImport);
        if (streq0(lower, "graphics") || streq0(lower, "windows") || streq0(lower, "ui") || streq0(lower, "linq") || streq0(lower, "reflection")) { fcSetAdd(P->ownBuiltIn, lower); fcSetAdd(&L->nativeImports, lower); }
    }
    c->sharedIncluded = fcListNew(c);
    for (i = 0; plan->files != 2 && i < plan->sources->count; i++) {
        const char* full;
        if (!((PjSource*)plan->sources->items[i])->path) continue;   /* (a text without a file: `forge data`) */
        full = pjFull(c, ((PjSource*)plan->sources->items[i])->path, ".");
        if (fcSetAdd(done, full)) fcListAdd(c, c->sharedIncluded, (void*)full);
    }
    c->resourcePaths = fcListNew(c);
    c->resourceNames = fcListNew(c);
    c->directiveHook = pjLinkDirective;
    c->directiveState = P;
    if (!fcReadSource(c, in->prelude, &src, &len)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "cannot read the prelude '%s'", in->prelude));
    {
        char cwd[4096];
        if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, ".");
        fcListAdd(c, processed, fcPreprocess(c, src, len, fcStr(c, cwd)));
    }
    c->noWarnNow = plan->settings->noWarn;   /* (for its sources and what they include; pjReadSources has filtered the warnings of the markup) */
    pjNoWarnCheck(c, plan);
    for (i = 0; i < plan->sources->count; i++) {
        const PjSource* s = (const PjSource*)plan->sources->items[i];
        const char* full = s->path ? pjFull(c, s->path, ".") : NULL;
        FcProcessed* p;
        pjCollectSourceWarnings(c, s);
        L->ownSource = true;
        if (plan->files == 2 || !full) {
            /* (texts: from BasePath, else the current folder; no name) */
            char cwd[4096];
            if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, ".");
            p = pjPreprocessText(c, s->text, plan->baseFolder ? plan->baseFolder : fcStr(c, cwd));
            p->name = NULL;
        } else {
            p = pjPreprocessText(c, s->text, fcDirectoryName(c, full));
            p->name = plan->files == 1 ? fcStr(c, pjFileName(full)) : pjRelative(c, plan->project->project->directory, full);
        }
        L->ownSource = false;
        fcDriverOwnSource(L, p);
        fcListAdd(c, processed, p);
    }
    c->noWarnNow = NULL;
    /* the libraries the sources import (and what they need, the needed ones first) - a file may import more */
    if (P->projectImports->count > 0) {
        FcDict* byImport = fcDictNew(c, FC_KEY_STR);   /* lower import name -> FcList* of (FcProcessed*, path) pairs */
        FcList* order;
        bool more = true;
        while (more) {
            more = false;
            order = pjLibraryOrder(c, plan, fcListCopy(c, P->projectImports));
            for (i = 0; i < order->count; i++) {
                const PjLibrary* lib = (const PjLibrary*)order->items[i];
                FcList* files;
                if (fcDictHas(byImport, pjLower(c, lib->importName))) continue;
                more = true;
                files = fcListNew(c);
                c->noWarnNow = lib->settings ? lib->settings->noWarn : NULL;   /* (the library's own setting, not the program's) */
                for (k = 0; k < lib->sources->count; k++) {
                    const PjSource* s = (const PjSource*)lib->sources->items[k];
                    int arrayWidth = L->directiveArrayWidth;
                    FcProcessed* p = pjPreprocessText(c, s->text, fcDirectoryName(c, pjFull(c, s->path, ".")));
                    L->directiveArrayWidth = arrayWidth;   /* (the setting of the program counts, not one of a library) */
                    pjCollectSourceWarnings(c, s);
                    p->name = fcFmt(c, "%s/%s", lib->project->project->name, pjFileName(s->path));
                    p->module = lib->importName;
                    p->qualify = pjLibraryNamespace(lib);
                    fcListAdd(c, files, p);
                    fcListAdd(c, files, (void*)s->path);
                }
                c->noWarnNow = NULL;
                fcDictPut(byImport, pjLower(c, lib->importName), files);
            }
        }
        order = pjLibraryOrder(c, plan, fcListCopy(c, P->projectImports));
        for (i = 0; i < order->count; i++) {
            FcList* files = (FcList*)fcDictGet(byImport, pjLower(c, ((const PjLibrary*)order->items[i])->importName));
            if (files) for (k = 0; k < files->count; k += 2) { fcListAdd(c, libraryFiles, files->items[k]); fcListAdd(c, libraryPaths, files->items[k + 1]); }
        }
    }
    firstUserSource += pjInsertPreludes(P, processed);
    /* the libraries of the project come before the code of the project */
    for (i = 0; i < libraryFiles->count; i++) fcListInsert(c, processed, 1 + i, libraryFiles->items[i]);
    firstUserSource += libraryFiles->count;
    c->directiveHook = NULL;
    /* CheckPackageReferences */
    for (i = 0; i < plan->packages->count; i++) {
        const PjReference* r = (const PjReference*)plan->packages->items[i];
        const char* name = r->package;
        const char* at = strchr(name, '@');
        const char* installed = NULL;
        const char* version = NULL;
        int m;
        if (strlen(name) >= 7 && pjIEq(fcStrN(c, name, 7), "github:")) {
            /* (FindBySpec: the package the lock file names for the repository) */
            const char* repository = pjGitHubRepository(c, name);
            name = repository ? pjLockedPackage(c, L->store.root, repository) : NULL;
        } else if (at && at > name) name = fcStrN(c, name, (size_t)(at - name));
        if (!L->store.loaded) fcStoreLoad(c, &L->store);
        for (m = 0; name && m < L->store.imports->count; m++) {
            const FcPkgImport* pi = (const FcPkgImport*)L->store.imports->items[m];
            if (pi->packageName && pjIEq(pi->packageName, name)) { installed = pi->packageName; version = pi->packageVersion; break; }
        }
        if (!installed) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, fcFmt(c, "The project '%s' references the package '%s', which is not installed (`ember install %s`).", plan->project->project->name, r->package, r->package));
        if (r->version && pkIsVersion(c, r->version) && version && pkIsVersion(c, version) && pjVersionCompare(c, version, r->version) < 0)
            fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, fcFmt(c, "The project '%s' needs the package '%s' %s or newer, %s is installed.", plan->project->project->name, r->package, r->version, version));
    }
    sourceModules = fcListNew(c);
    for (i = 0; i < processed->count; i++) fcListAdd(c, sourceModules, i == 0 ? (void*)"core" : (void*)((FcProcessed*)processed->items[i])->module);
    { char step[64]; snprintf(step, sizeof step, "Compiling fire: parsing %d sources", processed->count); fcMonitorStep(0, step, 0, 4); }   /* (for a build that reports) */
    arr = (FcProcessed**)fcAlloc(c, sizeof(FcProcessed*) * (size_t)processed->count);
    for (i = 0; i < processed->count; i++) arr[i] = (FcProcessed*)processed->items[i];
    intWidth = intOverride ? intOverride : plan->settings->intWidth != FC_NULL_INT ? plan->settings->intWidth : L->directiveIntWidth != FC_NULL_INT ? L->directiveIntWidth : t ? t->intWidth : 64;
    c->wideElems = intWidth < 64;
    fcMapBegin(c, processed, sourceModules);
mapAgain:
    program = fcParseMultiple(c, arr, processed->count);
    if (c->testDriver && fcTestDriverApply(c, program, processed, firstUserSource)) fcListAdd(c, sourceModules, NULL);   /* (`forge test`) */
    /* CheckLibraryHasNoEntryPoint */
    if (plan->project->project->type == PJ_LIBRARY || plan->entryFile) {   /* (of a script: every file but the script itself) */
        FcList* errors = fcListNew(c);
        int userCount = plan->sources->count;
        for (i = 0; i < program->count; i++) {
            const FcStmt* s = (const FcStmt*)program->items[i];
            if (s->source < firstUserSource || s->source >= firstUserSource + userCount) continue;
            if (pjIsDeclaration(s)) continue;
            if (plan->entryFile && streq0(((const PjSource*)plan->sources->items[s->source - firstUserSource])->path, plan->entryFile)) continue;
            if (plan->entryFile) fcThrow(c, FC_ERR_LINKER, s->line, 0, ((const PjSource*)plan->sources->items[s->source - firstUserSource])->path,
                fcFmt(c, "Only the script %s has statements at the top level - put this one into a function or a class.", pjFileName(plan->entryFile)));
            fcListAdd(c, errors, (void*)fcFmt(c, "%s:%d: a library has no entry point - this statement would run at the top level (put it in a function or a class).",
                pjFileName(((const PjSource*)plan->sources->items[s->source - firstUserSource])->path), s->line));
            if (errors->count >= 20) break;
        }
        if (errors->count > 0) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, fgJoin(c, errors, "\n"));
    }
    fcMonitorStep(0, "Compiling fire: resolving names", 1, 4);
    fcSetArrayWidth(c, intWidth, plan->settings->arrayWidth, L->directiveArrayWidth, t ? t->arrayWidth : 0);
    resolved = fcResolve(c, program, &L->natives);
    if (in->o && in->o->openWorld) fcResolveResumes(c, resolved);
    floatWidth = floatOverride ? floatOverride : plan->settings->floatWidth != FC_NULL_INT ? plan->settings->floatWidth : L->directiveFloatWidth != FC_NULL_INT ? L->directiveFloatWidth : t ? t->floatWidth : 64;
    c->programWordWidth = t ? t->wordWidth : 64;
    fcMonitorStep(0, "Compiling fire: checking types", 2, 4);
    if (in->o) {   /* (a native build that is no debug build: the static types for the generator, as in fgLinkNativeKind) */
        int mode = in->o->mode >= 0 ? in->o->mode : plan->settings->mode ? (streq0(plan->settings->mode, "debug") ? 0 : 1) : L->executionMode;
        if (mode != 0) resolved->typeNotes = fcDictNew(c, FC_KEY_PTR);
    }
    fcTypeCheckRun(c, program, resolved, strict, firstUserSource, firstUserSource, intWidth, floatWidth, fcNativeReturnTypes(L));
    if (fcMapAgain(c)) goto mapAgain;   /* (`map!T x`: mapping.c) */
    fcCheckLinks(c, resolved, &L->store);
    /* (a program: E6004; the sources of the command line - no project - name no file, as the warnings of the type checker) */
    if (plan->project && plan->project->project->type != PJ_LIBRARY) fcDriverCheck(c, L, processed, program, resolved, plan->files == 0);
    /* (the project's settings.globalJobs before `#globaljobs`; after it "globalJobs" of fire.native.json, a native build) */
    fcMonitorStep(0, "Compiling fire: generating bytecode", 3, 4);
    compiled = fcCompileJobs(c, program, resolved, &L->registry, false, plan->settings->globalJobs ? nbGlobalJobsParse(c, plan->settings->globalJobs) : -1, in->o ? in->o->globalJobs - 1 : -1);
    linked = (FcLinked*)fcAlloc(c, sizeof *linked);
    notSerializable = fcDictNew(c, FC_KEY_STR);
    total = processed->count;
    for (i = 0; i < processed->count; i++) if (((FcProcessed*)processed->items[i])->notSerializable) fcSetAdd(notSerializable, fcFmt(c, "%d", i));
    if (fcDictCount(notSerializable) > 0)
        FC_DICT_EACH(compiled->classes, e) {
            FcRtClass* rc = (FcRtClass*)e->value;
            if (rc->decl && fcDictHas(notSerializable, fcFmt(c, "%d", rc->decl->h.source))) rc->notSerializable = true;
        }
    fcResourceEntries(c, compiled->resources);
    /* (`Resources` of the options of a build script: after those of the sources - Resource.Find takes the last one of a name) */
    if (plan->settings->resources) for (i = 0; i + 1 < plan->settings->resources->count; i += 2) {
        const char* file = (const char*)plan->settings->resources->items[i + 1];
        if (!nbFileExists(file)) fcThrow(c, FC_ERR_LINKER, 0, 0, NULL, fcFmt(c, "The file '%s' of the resource '%s' does not exist.", file, (const char*)plan->settings->resources->items[i]));
        fcListAdd(c, compiled->resources, fcResourceEntry(c, file, (const char*)plan->settings->resources->items[i]));
    }
    /* the file types the program declares (`fileTypes`): a resource of their data after those of the sources, read with Setup.FileType.Declared() - in the
     * VM, a packed file and a native build alike (docs/tools/projects.md "File types") */
    if (plan->project && plan->project->project->type != PJ_LIBRARY) {
        const char* data = pjFileTypesData(c, plan->project->project);
        if (data) {
            FcResourceEntry* r = (FcResourceEntry*)fcAlloc(c, sizeof *r);
            r->name = PJ_FILETYPES_RESOURCE;
            r->data = (const uint8_t*)data;
            r->size = strlen(data);
            fcListAdd(c, compiled->resources, r);
        }
    }
    for (i = 0; i < c->customUnits->count; i++) fcListAdd(c, compiled->customUnits, c->customUnits->items[i]);
    if (t)
        FC_DICT_EACH(&L->nativeImports, e)
            if (!fgTargetHasImport(t, (const char*)e->key)) {
                FcList* avail = fcListNew(c);
                for (k = 0; k < t->importCount; k++) fcListAdd(c, avail, (void*)t->imports[k]);
                fcThrow(c, FC_ERR_NOTSUPPORTED, 0, 0, NULL, fcFmt(c, "The library '%s' is not available on the target '%s' (available: %s).", (const char*)e->key, t->name, fgJoin(c, avail, ", ")));
            }
    /* ApplySettings: the project's settings before the tags of the sources */
    if (plan->settings->intWidth != FC_NULL_INT) L->directiveIntWidth = plan->settings->intWidth;
    if (plan->settings->mode) L->executionMode = streq0(plan->settings->mode, "debug") ? 0 : streq0(plan->settings->mode, "performance") ? 2 : 1;
    if (plan->settings->floatWidth != FC_NULL_INT) L->directiveFloatWidth = plan->settings->floatWidth;
    /* (and the subsystem, the version info and the icon over #noconsole, #name, ... #icon - what a native build for Windows writes
     * into the program, the subsystem also into a program of the VM) */
    if (plan->settings->subsystem) L->asmInfo.gui = streq0(plan->settings->subsystem, "gui");
    if (plan->settings->name) fcLinkerAsmInfo(&L->asmInfo, "name", plan->settings->name);
    if (plan->settings->codename) fcLinkerAsmInfo(&L->asmInfo, "codename", plan->settings->codename);
    if (plan->settings->description) fcLinkerAsmInfo(&L->asmInfo, "description", plan->settings->description);
    if (plan->settings->author) fcLinkerAsmInfo(&L->asmInfo, "author", plan->settings->author);
    if (plan->settings->comments) fcLinkerAsmInfo(&L->asmInfo, "comments", plan->settings->comments);
    if (plan->settings->icon) fcLinkerAsmInfo(&L->asmInfo, "icon", plan->settings->icon);
    if (plan->settings->version) fcLinkerAsmInfo(&L->asmInfo, "version", plan->settings->version);
    if (plan->settings->fileVersion) fcLinkerAsmInfo(&L->asmInfo, "fileversion", plan->settings->fileVersion);
    linked->asmInfo = &L->asmInfo;
    floatWidth = floatOverride ? floatOverride : L->directiveFloatWidth != FC_NULL_INT ? L->directiveFloatWidth : t ? t->floatWidth : 64;
    if (floatWidth != 32 && floatWidth != 64) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, "The float width must be 32 or 64.");
    if (floatWidth == 32) fcNarrow(c, compiled, fcNarrowFloat, 32);
    intWidth = intOverride ? intOverride : L->directiveIntWidth != FC_NULL_INT ? L->directiveIntWidth : t ? t->intWidth : 64;
    if (intWidth < 64) fcNarrow(c, compiled, fcNarrowInt, intWidth);
    linked->program = compiled;
    linked->floatWidth = floatWidth;
    linked->intWidth = intWidth;
    linked->wordWidth = t ? t->wordWidth : 64;
    linked->arrayWide = c->arrayWide;
    linked->firstUserSource = firstUserSource;
    linked->mode = in->o ? (in->o->mode >= 0 ? in->o->mode : L->executionMode) : (in->modeOverride >= 0 ? in->modeOverride : L->executionMode);
    linked->nativeImports = &L->nativeImports;
    fcPackageNativesOf(L, &linked->packageNatives, &linked->packageNativeLibraries, &linked->packageNativeCapabilities);
    /* SourceFilesOf: the files of the libraries behind the prelude, the files of the program at the end; SourceHashesOf: the program's */
    linked->sourceFiles = fcListNew(c);
    linked->sourceHashes = fcListNew(c);
    for (i = 0; i < total; i++) { fcListAdd(c, linked->sourceFiles, NULL); fcListAdd(c, linked->sourceHashes, NULL); }
    for (i = 0; i < libraryPaths->count && 1 + i < total; i++) linked->sourceFiles->items[1 + i] = libraryPaths->items[i];
    for (i = 0; i < plan->sources->count && firstUserSource + i < total; i++) {   /* (the program's files from firstUserSource on - `forge test`: the driver "<tests>" after them) */
        const PjSource* s = (const PjSource*)plan->sources->items[i];
        linked->sourceFiles->items[firstUserSource + i] = s->path ? (void*)pjFull(c, s->path, ".") : NULL;
        linked->sourceHashes->items[firstUserSource + i] = (void*)fcSha256OfText(c, s->text);
    }
    fcLinkIncludedFiles(c, linked);   /* (the `#include`d files as sources of their own) */
    fcLinkTrace(c, linked, program, processed, plan->settings->stackTrace, t ? t->stackTrace - 1 : -1, firstUserSource, plan->sources->count);
    fcLinkStackGuard(linked, plan->settings->stackGuard);
    fcLinkMemoryReserve(linked, plan->settings->memoryReserve);
    linked->optimize = in->o ? (in->o->optimize >= 0 ? in->o->optimize : t->optimize) : 0;
    fcLinkIncludedModules(c, sourceModules);
    linked->sourceModules = sourceModules;
    linked->moduleDeps = pjModuleDependencies(L, plan, processed);
    linked->sourceTextHashes = fgSourceTextHashes(c, processed);
    if (registry) *registry = &L->registry;
    if (in->storeOut) *in->storeOut = &L->store;
#ifndef FIRE_FORGE_LIBRARY
    neEnsureFor(c, linked, &L->store);   /* (a program that imports script: libfirevm, which its natives load - build/embedlib.c) */
#endif
    return linked;
}
