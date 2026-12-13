/* native/forge/project/standard.c - the standard packages (Phase D 3, commit de45e7e4): src/fire.Compiler/StandardSources.cs (Projects, ImportsOf, HashOf,
 * the stamps `.source-stamps.json`, EnsureInstalled, Install, UsePrebuilt) and PackageStore.Install (src/fire.Package.Manager): what forge does when it starts -
 * the projects of Source/Packages.firesln next to the program that are not installed yet, or that changed since, are packed (ProjectBuilder.PackLibrary) and
 * installed into the store, with a library from Prebuilt/ when it belongs to their C. The same stamps as the C# forge: what the one installed, the other does
 * not install again. `forge-c install-standard` does it on its own (Program.cs). ember stays the C# program (installing from the sources, from GitHub). */

static FcList* svFindImportNames(FcCtx* c, const uint16_t* s, int n);   /* (serve_index.c: ImportedPreludes.FindImportNames) */

/* ImportsOf: the names the files of a project import (`#import "name"`), not its tests */
static FcList* nsImportsOf(FcCtx* c, const PjLoaded* project) {
    FcList* names = fcListNew(c);
    int i, k;
    for (i = 0; i < project->files->count; i++) {
        FcU16 text = {0};
        FcList* found;
        if (!fcReadText((const char*)project->files->items[i], &text)) continue;
        found = svFindImportNames(c, text.p, text.len);
        fcU16Free(&text);
        for (k = 0; k < found->count; k++) if (!pjListHasIgnoreCase(names, (const char*)found->items[k])) fcListAdd(c, names, found->items[k]);
    }
    return names;
}
/* Projects: the projects of the solution in the order they are packed - a project after the ones whose imports it uses */
static void nsVisit(FcCtx* c, PjLoaded* p, PjWorkspace* w, FcList* result, FcList* visiting) {
    FcList* imports;
    int i, k;
    if (pjInList(result, p) || pjInList(visiting, p)) return;
    fcListAdd(c, visiting, p);
    imports = nsImportsOf(c, p);
    for (i = 0; i < imports->count; i++)
        for (k = 0; k < w->members->count; k++) {
            PjLoaded* dep = (PjLoaded*)w->members->items[k];
            if (pjIEq(pjImportName(c, dep->project), (const char*)imports->items[i])) { if (dep != p) nsVisit(c, dep, w, result, visiting); break; }
        }
    fcListAdd(c, result, p);
}
static FcList* nsProjects(FcCtx* c, PjWorkspace* w) {
    FcList* result = fcListNew(c);
    FcList* visiting = fcListNew(c);
    int i;
    for (i = 0; i < w->members->count; i++) nsVisit(c, (PjLoaded*)w->members->items[i], w, result, visiting);
    return result;
}
/* HashOf: every file of the project's folder but the tests (and bin/, obj/) - its path relative to the folder and a newline, then its bytes; upper-case hex */
static void nsFilesOf(FcCtx* c, const char* dir, const char* rel, FcList* out) {
    DIR* d = opendir(rel[0] ? nbCombine(c, dir, rel) : dir);
    struct dirent* e;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        const char* name = e->d_name;
        const char* r;
        const char* full;
        struct stat st;
        if (streq0(name, ".") || streq0(name, "..")) continue;
        r = rel[0] ? fcFmt(c, "%s/%s", rel, name) : fcStr(c, name);
        full = nbCombine(c, dir, r);
        if (stat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) nsFilesOf(c, dir, r, out);
        else if (S_ISREG(st.st_mode)) fcListAdd(c, out, (void*)r);
    }
    closedir(d);
}
static const char* nsHashOf(FcCtx* c, const PjLoaded* project) {
    FcList* all = fcListNew(c);
    FcSha256 h;
    int i;
    nsFilesOf(c, project->project->directory, "", all);
    if (all->count > 1) qsort(all->items, (size_t)all->count, sizeof(void*), fcCmpOrdinal);
    fcShaInit(&h);
    for (i = 0; i < all->count; i++) {
        const char* rel = (const char*)all->items[i];
        size_t n = 0;
        uint8_t* data;
        if ((strlen(rel) > 8 && fcAsciiIEq(fcStrN(c, rel, 8), "testing/")) || fcStartsWith(rel, "bin/") || fcStartsWith(rel, "obj/")) continue;
        fcShaUpdate(&h, (const uint8_t*)rel, strlen(rel));
        fcShaUpdate(&h, (const uint8_t*)"\n", 1);
        data = fbReadFile(nbCombine(c, project->project->directory, rel), &n);
        if (data && n) fcShaUpdate(&h, data, n);
        free(data);
    }
    return nlUpper(c, fcShaHex(c, &h));
}

/* ---- the stamps: Dictionary<string, string> as System.Text.Json reads and writes it (indented) ---- */
typedef struct NsStamps { FcList* names; FcList* hashes; } NsStamps;
static NsStamps nsLoadStamps(FcCtx* c, const char* root) {
    NsStamps s;
    FcJson* j = nbReadJsonLenient(c, nbCombine(c, root, ".source-stamps.json"));
    int i;
    s.names = fcListNew(c); s.hashes = fcListNew(c);
    if (!j || j->kind != FJ_OBJ) return s;
    for (i = 0; i < j->keys->count; i++) {
        const FcJson* v = (const FcJson*)j->items->items[i];
        if (!v || v->kind != FJ_STR) { s.names = fcListNew(c); s.hashes = fcListNew(c); return s; }   /* (a JsonException: no stamps) */
        fcListAdd(c, s.names, j->keys->items[i]);
        fcListAdd(c, s.hashes, (void*)v->s);
    }
    return s;
}
static const char* nsStampOf(const NsStamps* s, const char* name) {
    int i;
    for (i = 0; i < s->names->count; i++) if (streq0((const char*)s->names->items[i], name)) return (const char*)s->hashes->items[i];
    return NULL;
}
static void nsSetStamp(FcCtx* c, NsStamps* s, const char* name, const char* hash) {
    int i;
    for (i = 0; i < s->names->count; i++) if (streq0((const char*)s->names->items[i], name)) { s->hashes->items[i] = (void*)hash; return; }
    fcListAdd(c, s->names, (void*)name);
    fcListAdd(c, s->hashes, (void*)hash);
}
static void nsSaveStamps(FcCtx* c, const char* root, const NsStamps* s) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "{");
    for (i = 0; i < s->names->count; i++) {
        fcBufStr(&b, i ? ",\n  " : "\n  ");
        nlJsonString(&b, (const char*)s->names->items[i]);
        fcBufStr(&b, ": ");
        nlJsonString(&b, (const char*)s->hashes->items[i]);
    }
    fcBufStr(&b, s->names->count ? "\n}" : "}");
    nbMkdirs(c, root);
    nbWriteBytes(c, nbCombine(c, root, ".source-stamps.json"), b.p, b.len);
    fcBufFree(&b);
}

/* what the error E6003 (a package of the store older than the source that uses it, linker.c fcCheckLinks) adds when the package is a standard one: where it came
 * from. A standard package is installed from the Source/ folder next to forge (nsEnsureInstalledIn: its stamp in the store is the hash of that folder's project),
 * and Source/ of a distribution can be older than the checkout the program is built from. NULL: nothing to say (no Source/ next to forge, the package was not
 * installed from it, or the folder cannot be read). */
static const char* nsStaleNote(FcCtx* c, const char* storeRoot, const char* packageName) {
    FcCtx step;
    const char* volatile note = NULL;
    const char* folder = nbCombine(c, nbBaseDirectory, "Source");
    const char* solution = nbCombine(c, folder, "Packages.firesln");
    if (!nbFileExists(solution)) return NULL;
    fcCtxInit(&step);
    FC_TRY(&step) {
        NsStamps stamps = nsLoadStamps(&step, storeRoot);
        const char* known = nsStampOf(&stamps, packageName);
        PjWorkspace* w = known ? pjWorkspaceOpen(&step, solution) : NULL;
        int i;
        for (i = 0; w && i < w->members->count; i++) {
            const PjLoaded* p = (const PjLoaded*)w->members->items[i];
            if (!pjIEq(p->project->name, packageName)) continue;
            if (streq0(known, nsHashOf(&step, p)))
                note = fcStr(c, fcFmt(&step, "it is the one of the Source/ folder next to forge (%s), which can be older than your checkout: copy the checkout's packages there, or install them from the checkout", folder));
            else
                note = fcStr(c, fcFmt(&step, "the Source/ folder next to forge (%s) has another version of it than the installed one - forge installs it when it starts (see the message there)", folder));
            break;
        }
    } FC_CATCH(&step) {
        note = NULL;
    } FC_END_TRY;
    fcCtxFree(&step);
    return note;
}

/* PackageStore.Install: the package file into the store (in place of an installed package of the same name); an import of another package is an error */
static void nsStoreInstall(FcCtx* c, const char* root, const char* fpk) {
    PkManifest* m = pkReadManifest(c, fpk);
    FcStore store;
    const char* temp;
    const char* target;
    int i;
    memset(&store, 0, sizeof store);
    store.root = root;
    for (i = 0; i < m->imports->count; i++) {
        FcPkgImport* other = fcStoreFindImport(c, &store, ((PkImport*)m->imports->items[i])->name);
        if (other && other->packageName && !pjIEq(other->packageName, m->name))
            pkThrow(c, fcFmt(c, "The import '%s' already belongs to the package '%s'.", ((PkImport*)m->imports->items[i])->name, other->packageName));
    }
    nbMkdirs(c, root);
    temp = nbCombine(c, root, fcFmt(c, ".tmp-%s", nbGuid(c)));
    FC_TRY(c) {
        pkExtract(c, fpk, temp);
    } FC_CATCH(c) {
        if (nbDirExists(temp)) nbDeleteTree(c, temp);
        fcRethrow(c);
    } FC_END_TRY;
    target = nbCombine(c, root, m->name);
    if (nbDirExists(target)) nbDeleteTree(c, target);
    if (rename(temp, target) != 0) { nbDeleteTree(c, temp); pkThrow(c, fcFmt(c, "Could not install the package into '%s'.", target)); }
}
/* UsePrebuilt: the library built for this machine with the programs (Prebuilt/<package>/<rid>/) next to the installed package, when it belongs to its C now */
static void nsUsePrebuilt(FcCtx* c, const char* root, const char* packageName) {
    FcStore store;
    FcDict* cache = fcDictNew(c, FC_KEY_PTR);
    int i;
    memset(&store, 0, sizeof store);
    store.root = root;
    fcStoreLoad(c, &store);
    for (i = 0; i < store.imports->count; i++) {
        FcPkgImport* pi = (FcPkgImport*)store.imports->items[i];
        FgInstImport* imp;
        const char* lib;
        const char* hash;
        const char* key;
        const char* have;
        const char* target;
        if (!pi->packageName || !streq0(pi->packageName, packageName)) continue;
        imp = fgInstalledImport(c, cache, pi);
        if (!imp->native) continue;
        lib = nbCombine(c, nbCombine(c, nbCombine(c, nlPrebuiltFolder(c), packageName), nlRid()), nlFileNameFor(c, imp));
        if (!nbFileExists(lib) || !(hash = nlReadTrimmed(c, fcFmt(c, "%s.hash", lib))) || !streq0(hash, nlNativeHashOf(c, cache, &store, imp))) continue;
        key = nlRuntimeKeyOf(c, nlWrapperOf(c, cache, &store, imp));
        if (!(have = nlReadTrimmed(c, nlKeyFile(c, lib))) || !streq0(have, key)) continue;
        target = nbCombine(c, nbCombine(c, nbCombine(c, imp->dir, "lib"), nlRid()), nbFileName(lib));
        nbMkdirs(c, fcDirectoryName(c, target));
        nbCopyFile(c, lib, target);   /* (a new file: newer than the sources, Locate takes it) */
        nbWriteText(c, nlKeyFile(c, target), key);
    }
}

/* ---- the libraries the store keeps (Packages/<package>/lib/<rid>/): never older than the sources and the runtime of this forge ----
 * forge itself takes a library only when it fits (nlLocate: not older than the C of its package, built for this runtime - the key in `.runtime`), but the
 * VM looks for a library by its file name, Packages/ before Prebuilt/ (native/vm/vm_pkg.c). A library left in the store by an earlier forge - built for
 * an older runtime, or for the older C of another package (the library of graphics and windows lies in fire-graphics and holds the C of fire-windows
 * too) - would then be loaded instead of the fitting one of Prebuilt/, without the natives that came since ("does not export the native function").
 * So the store remembers the runtime it was checked with (`.runtime-stamp`: the fingerprint of the runtime for this machine, nlFingerprint); when forge
 * brings another one, or a package was installed, every library of the store is checked like nlLocate checks it, and one that does not fit is removed
 * (with its `.runtime`) and replaced from Prebuilt/ where that one fits; the others are built again when a program needs them (pkglib, forge run). */
static void nsLog(FILE* log, void (*logHook)(const char*), const char* fc8);
static const char* nsStampFile(FcCtx* c, const char* root) { return nbCombine(c, root, ".runtime-stamp"); }
/* the library at `path` fits: not older than `newest` (the sources) and built for `key` */
static bool nsFits(FcCtx* c, const char* path, long long newest, const char* key) { return nlWriteTicks(path) >= newest && nlSameRuntime(c, path, key); }
static void nsDropLibrary(FcCtx* c, const char* path, const char* package, FILE* log, void (*logHook)(const char*)) {
    remove(path);
    remove(nlKeyFile(c, path));
    nsLog(log, logHook, fcFmt(c, "Removed the outdated library %s of %s: it was built for other sources or another runtime than this forge's.", nbFileName(path), package));
}
/* the check of every library of the store; the number removed */
static int nsDropStaleLibraries(FcCtx* c, const char* root, bool usePrebuilt, FILE* log, void (*logHook)(const char*)) {
    FcStore store;
    FcDict* cache = fcDictNew(c, FC_KEY_PTR);
    FgInstImport* graphics = NULL;
    FgInstImport* windows = NULL;
    FcList* refill = fcListNew(c);
    int i, dropped = 0;
    memset(&store, 0, sizeof store);
    store.root = root;
    fcStoreLoad(c, &store);
    for (i = 0; i < store.imports->count; i++) {
        FcPkgImport* pi = (FcPkgImport*)store.imports->items[i];
        FgInstImport* imp = fgInstalledImport(c, cache, pi);
        const char* path;
        const char* brought;
        if (streq0(imp->name, "graphics")) graphics = imp;
        if (streq0(imp->name, "windows")) windows = imp;
        if (!imp->native || imp->buildDirectory) continue;
        path = nbCombine(c, nbCombine(c, nbCombine(c, imp->dir, "lib"), nlRid()), nlFileNameFor(c, imp));
        if (!nbFileExists(path)) continue;
        if ((brought = nlPrebuilt(c, imp)) != NULL && streq0(fcFullPath(c, ".", brought), fcFullPath(c, ".", path))) continue;   /* (the package's own) */
        if (nsFits(c, path, nlNewestSource(c, imp), nlRuntimeKeyOf(c, nlWrapperOf(c, cache, &store, imp)))) continue;
        nsDropLibrary(c, path, imp->pkgName, log, logHook);
        dropped++;
        if (pi->packageName && !fcListHasStr(refill, pi->packageName)) fcListAdd(c, refill, (void*)pi->packageName);
    }
    /* the library of graphics and windows (EnsureGraphics) */
    if (graphics && windows) {
        const char* path = nbCombine(c, nbCombine(c, nbCombine(c, graphics->dir, "lib"), nlRid()), NL_GRAPHICS_FILE);
        if (nbFileExists(path)) {
            long long newest = nlNewestSource(c, graphics), w = nlNewestSource(c, windows);
            const char* key = nlRuntimeKeyOf(c, nlGenerateGraphicsWrapper(c, cache, &store, graphics, windows, fgHostTarget()));
            if (w > newest) newest = w;
            if (!nsFits(c, path, newest, key)) {
                const char* prebuilt = nbCombine(c, nbCombine(c, nbCombine(c, nlPrebuiltFolder(c), "fire-gfx"), nlRid()), NL_GRAPHICS_FILE);
                const char* hash;
                nsDropLibrary(c, path, graphics->pkgName, log, logHook);
                dropped++;
                /* (the one of Prebuilt/ in its place when it fits - the VM finds it there anyway; forge takes it where it is) */
                if (usePrebuilt && nbFileExists(prebuilt) && (hash = nlReadTrimmed(c, fcFmt(c, "%s.hash", prebuilt))) != NULL
                    && streq0(hash, nlGraphicsSourceHash(c, cache, &store, graphics, windows)) && nlSameRuntime(c, prebuilt, key)
                    && nbCopyFile(c, prebuilt, path)) nbWriteText(c, nlKeyFile(c, path), key);
            }
        }
    }
    if (usePrebuilt) for (i = 0; i < refill->count; i++) nsUsePrebuilt(c, root, (const char*)refill->items[i]);
    return dropped;
}

/* CompileErrors.Describe: every error of a resolver, compiler or type check with " (line)" (a type check: when it has one), else the Message of the exception - of a lexer and a
 * parser error with its position "(line:column)", of a parser error behind the file */
static const char* nsDescribe(FcCtx* c) {
    const FcError* e = &c->err;
    FcList* parts;
    FcList* diags;
    int i;
    if (e->kind == FC_ERR_LEX) return fcFmt(c, "%s (%d:%d)", e->message, e->line, e->column);
    if (e->kind == FC_ERR_PARSE) return e->file ? fcFmt(c, "%s: %s (%d:%d)", e->file, e->message, e->line, e->column) : fcFmt(c, "%s (%d:%d)", e->message, e->line, e->column);
    if (e->kind != FC_ERR_RESOLVE && e->kind != FC_ERR_COMPILE && e->kind != FC_ERR_TYPECHECK) return e->message ? e->message : "?";
    parts = fcListNew(c);
    diags = fcDiagnosticsOf(c, &c->err, NULL);
    for (i = 0; i < diags->count; i++) {
        const FcDiagnostic* d = (const FcDiagnostic*)diags->items[i];
        fcListAdd(c, parts, (void*)(e->kind != FC_ERR_TYPECHECK || d->line > 0 ? fcFmt(c, "%s (%d)", d->message, d->line) : d->message));
    }
    return fgJoin(c, parts, "\n");
}
/* the messages of EnsureInstalled: to logHook (the report: one event per line), else to log */
static void nsLog(FILE* log, void (*logHook)(const char*), const char* fc8) {
    if (logHook) logHook(fc8);
    else if (log) { FcBuf u = {0}; fcBufStr(&u, ""); fcOut8(&u, fc8); fprintf(log, "%s\n", u.p); fcBufFree(&u); }
}
/* one installation at a time per store: a lock file (the C# forge took a named mutex, they did not see each other's); -1: it could not be made. `forge install` takes it too. */
static int nsLockStore(FcCtx* c, const char* storeRoot) {
    int fd;
    nbMkdirs(c, storeRoot);
    fd = open(nbCombine(c, storeRoot, ".source-lock"), O_RDWR | O_CREAT, 0644);
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) {
        long waiting = fcBgBegin("Waiting for another program that installs the packages", 0, 0);
        flock(fd, LOCK_EX);
        fcBgEnd(waiting);
    }
    return fd;
}
static void nsUnlockStore(int fd) { if (fd >= 0) { flock(fd, LOCK_UN); close(fd); } }
/* EnsureInstalled(log, folder, store, prebuiltFolder): the projects of `folder` (Source/ next to forge-c) into the store; usePrebuilt: the libraries of Prebuilt/ next
 * to forge-c go along (UsePrebuilt; prebuild-standard: not) */
static int nsEnsureInstalledIn(const char* prelude, const char* sourceFolder, const char* storeRoot, bool usePrebuilt, FILE* log, void (*logHook)(const char*)) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    const char* folder;
    const char* solution;
    volatile int installed = 0;
    volatile int lockFd = -1;
    fcCtxInit(c);
    folder = sourceFolder ? sourceFolder : nbCombine(c, nbBaseDirectory, "Source");
    solution = nbCombine(c, folder, "Packages.firesln");
    if (!nbFileExists(solution)) { fcCtxFree(c); return 0; }
    FC_TRY(c) {
        PjWorkspace* w;
        FcList* projects;
        NsStamps stamps;
        FcList* due = fcListNew(c);
        FcList* dueHash = fcListNew(c);
        FcStore store;
        volatile int i;
        lockFd = nsLockStore(c, storeRoot);
        stamps = nsLoadStamps(c, storeRoot);
        w = pjWorkspaceOpen(c, solution);
        projects = nsProjects(c, w);
        memset(&store, 0, sizeof store);
        store.root = storeRoot;
        fcStoreLoad(c, &store);
        for (i = 0; i < projects->count; i++) {
            PjLoaded* p = (PjLoaded*)projects->items[i];
            const char* hash = nsHashOf(c, p);
            const char* known = nsStampOf(&stamps, p->project->name);
            bool there = false;
            int k;
            for (k = 0; k < store.imports->count; k++) { const FcPkgImport* pi = (const FcPkgImport*)store.imports->items[k]; if (pi->packageName && pjIEq(pi->packageName, p->project->name)) there = true; }
            if (there && known && streq0(known, hash)) continue;
            fcListAdd(c, due, p);
            fcListAdd(c, dueHash, (void*)hash);
        }
        for (i = 0; i < due->count; i++) {
            PjLoaded* p = (PjLoaded*)due->items[i];
            FcCtx step;
            const char* volatile failure = NULL;
            long background = fcBgBegin(fcFmt(c, "Installing the package %s (%d/%d)", p->project->name, i + 1, due->count), i, due->count);
            pjStepInit(&step);
            FC_TRY(&step) {
                PjPlan* plan = pjPlanCreate(w, p, false);
                const char* work = fcFmt(&step, "%sfire-source-%s", nbTempPath(&step), nbGuid(&step));
                const char* fpk;
                PjOut po;
                FcBuf ignored = {0};
                if (plan->errors->count > 0) pjThrow(&step, fgJoin(&step, plan->errors, "\n"));
                po.c = &step; po.seen = fcListNew(&step); po.err = &ignored;
                fcBufStr(&ignored, "");
                FC_TRY(&step) {
                    fpk = pjPackLibrary(&step, &po, plan, work, prelude, storeRoot, false);
                    nsLog(log, logHook, fcFmt(&step, "Installing the standard package %s %s from %s...", p->project->name, pjPackageVersion(&step, plan->settings->version), nbFileName(p->project->directory)));
                    nsStoreInstall(&step, storeRoot, fpk);
                    if (usePrebuilt) nsUsePrebuilt(&step, storeRoot, p->project->name);
                } FC_CATCH(&step) {
                    fcBufFree(&ignored);
                    if (nbDirExists(work)) nbDeleteTree(&step, work);
                    fcRethrow(&step);
                } FC_END_TRY;
                fcBufFree(&ignored);
                if (nbDirExists(work)) nbDeleteTree(&step, work);
            } FC_CATCH(&step) {
                if (pjIsCompileErrorKind(step.err.kind)) failure = fcStr(c, nsDescribe(&step));
                else if (step.err.kind == FC_ERR_PROJECT || step.err.kind == FC_ERR_PACKAGE) failure = fcStr(c, step.err.message);
                else failure = fcStr(c, step.err.message ? step.err.message : "?");
            } FC_END_TRY;
            fcCtxFree(&step);
            if (failure) { nsLog(log, logHook, fcFmt(c, "The standard package %s could not be installed: %s", p->project->name, failure)); fcBgEnd(background); continue; }
            nsSetStamp(c, &stamps, p->project->name, (const char*)dueHash->items[i]);
            installed++;
            nsSaveStamps(c, storeRoot, &stamps);
            fcBgEnd(background);
        }
        {
            /* the libraries of the store, when this forge brings another runtime than the one they were checked with, or a package came (above) */
            const char* runtime = nlFingerprint(c, fgHostTarget()->platform);
            const char* had = nlReadTrimmed(c, nsStampFile(c, storeRoot));
            if (installed > 0 || !had || !streq0(had, runtime)) {
                nsDropStaleLibraries(c, storeRoot, usePrebuilt, log, logHook);
                nbWriteText(c, nsStampFile(c, storeRoot), runtime);
            }
        }
    } FC_CATCH(c) {
        nsLog(log, logHook, fcFmt(c, "The standard packages could not be checked: %s", c->err.message ? c->err.message : "?"));
    } FC_END_TRY;
    nsUnlockStore(lockFd);
    fcCtxFree(c);
    return installed;
}
/* EnsureInstalled: packs and installs what is missing or changed; never fails - what goes wrong goes to log (stderr). Returns the number installed. */
static int nsEnsureInstalled(const char* prelude, const char* storeRoot, FILE* log) { return nsEnsureInstalledIn(prelude, NULL, storeRoot, true, log, NULL); }
