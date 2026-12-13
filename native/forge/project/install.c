/* native/forge/project/install.c - `forge install <package.fpk | project | solution | folder>`: a package file, or a library built from its project, into the package
 * store - the one thing `ember install <file>.fpk` and `forge build <library> -o <folder>` did in two steps (what spark's *Install Library*, *Install Package File* and
 * *Install Changed Packages of the Solution* ran), with the pieces forge has: the check and the packing of a library (pjPackLibrary, versionAutoIncrement with
 * pjAutoVersion / pjWriteProjectVersion), PackageStore.Install (nsStoreInstall) and the marks of the store (`.source-stamps.json`, the one `install-standard` keeps for
 * the standard packages: a hash of the folder of a project that was installed from it). docs/tools/forge.md "forge install". */

/* the project file a folder stands for: the one `.fireproj` in it, else the one `.firesln`; NULL with the reason in *why (nothing, or more than one) */
static const char* niProjectOfFolder(FcCtx* c, const char* dir, const char** why) {
    DIR* d = opendir(dir);
    struct dirent* e;
    FcList* projects = fcListNew(c);
    FcList* solutions = fcListNew(c);
    *why = NULL;
    if (d) {
        while ((e = readdir(d)) != NULL) {
            const char* dot = strrchr(e->d_name, '.');
            const char* full;
            struct stat st;
            if (!dot) continue;
            full = nbCombine(c, dir, e->d_name);
            if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
            if (pjIEq(dot, ".fireproj")) fcListAdd(c, projects, (void*)fcStr(c, e->d_name));
            else if (pjIEq(dot, ".firesln")) fcListAdd(c, solutions, (void*)fcStr(c, e->d_name));
        }
        closedir(d);
    }
    if (projects->count > 1) qsort(projects->items, (size_t)projects->count, sizeof(void*), fcCmpOrdinal);
    if (solutions->count > 1) qsort(solutions->items, (size_t)solutions->count, sizeof(void*), fcCmpOrdinal);
    if (projects->count == 1) return nbCombine(c, dir, (const char*)projects->items[0]);
    if (projects->count == 0 && solutions->count == 1) return nbCombine(c, dir, (const char*)solutions->items[0]);
    if (projects->count == 0 && solutions->count == 0) *why = fcFmt(c, "The folder '%s' has no project (.fireproj) or solution (.firesln).", dir);
    else *why = fcFmt(c, "The folder '%s' has more than one project (%s): name one of them.", dir, fgJoin(c, projects->count ? projects : solutions, ", "));
    return NULL;
}

/* the mark of a package taken from the marks of the store (a package file that is installed over it: the folder it came from is not what the store has now) */
static void niDropStamp(FcCtx* c, NsStamps* s, const char* name) {
    FcList* names = fcListNew(c);
    FcList* hashes = fcListNew(c);
    int i;
    for (i = 0; i < s->names->count; i++) {
        if (streq0((const char*)s->names->items[i], name)) continue;
        fcListAdd(c, names, s->names->items[i]);
        fcListAdd(c, hashes, s->hashes->items[i]);
    }
    s->names = names;
    s->hashes = hashes;
}

/* what the package needs that the store does not have (ember installs it from the sources of packages; forge only says so) */
static void niWarnMissing(FcCtx* c, const char* storeRoot, const PkManifest* m, FcBuf* err) {
    int i;
    for (i = 0; i < m->dependencies->count; i++) {
        const char* spec = (const char*)m->dependencies->items[i];
        const char* at = strchr(spec, '@');
        const char* name = at ? fcStrN(c, spec, (size_t)(at - spec)) : spec;
        FcStore store;
        bool there = false;
        int k;
        if (fcStartsWith(spec, "github:")) continue;
        memset(&store, 0, sizeof store);
        store.root = storeRoot;
        fcStoreLoad(c, &store);
        for (k = 0; k < store.imports->count && !there; k++) { const FcPkgImport* pi = (const FcPkgImport*)store.imports->items[k]; if (pi->packageName && pjIEq(pi->packageName, name)) there = true; }
        if (!there && !nbDirExists(nbCombine(c, storeRoot, name))) fcBufFmt(err, "warning: %s needs the package %s, which is not installed (ember install %s)\n", m->name, name, name);
    }
}

/* The package file into the store, in place of the installed package of the same name, under the lock of the store. `project` (a library that was packed from its
 * folder): its version is written back once the package is in (`bumped`, versionAutoIncrement) and the folder is marked as what the store has; a package file that is
 * installed on its own takes the mark of that name away. The libraries of the store are checked as after the install of the standard packages. */
static PkManifest* niInstall(FcCtx* c, const char* storeRoot, const char* fpk, const PjLoaded* project, const char* bumped, FcBuf* err) {
    PkManifest* volatile m = NULL;
    volatile int lock = -1;
    FC_TRY(c) {
        NsStamps stamps;
        const char* runtime;
        m = pkReadManifest(c, fpk);
        lock = nsLockStore(c, storeRoot);
        nsStoreInstall(c, storeRoot, fpk);
        nsUsePrebuilt(c, storeRoot, m->name);
        {
            FcList* names = fcListNew(c);
            int k;
            for (k = 0; k < m->imports->count; k++) fcListAdd(c, names, (void*)((PkImport*)m->imports->items[k])->name);
            printf("Installed %s %s (imports: %s).\n", m->name, m->version, fgJoin(c, names, ", "));
        }
        fflush(stdout);
        stamps = nsLoadStamps(c, storeRoot);
        if (project) {
            if (bumped) {
                if (pjWriteProjectVersion(c, project->project->filePath, bumped)) printf("%s: version %s (versionAutoIncrement)\n", project->project->name, bumped);
                else fcBufFmt(err, "warning: the version %s could not be written into %s\n", bumped, project->project->filePath);
            }
            nsSetStamp(c, &stamps, project->project->name, nsHashOf(c, project));   /* (after the version: the folder as it is now) */
        } else niDropStamp(c, &stamps, m->name);
        nsSaveStamps(c, storeRoot, &stamps);
        niWarnMissing(c, storeRoot, m, err);
        nsDropStaleLibraries(c, storeRoot, true, stdout, NULL);
        runtime = nlFingerprint(c, fgHostTarget()->platform);
        nbWriteText(c, nsStampFile(c, storeRoot), runtime);
    } FC_CATCH(c) {
        nsUnlockStore(lock);
        fcRethrow(c);
    } FC_END_TRY;
    nsUnlockStore(lock);
    return m;
}

static const char* const niUsage =
    "usage: forge install <package.fpk | project.fireproj | solution.firesln | folder> [-p <project>] [-o <folder>]\n"
    "  installs a package file into the package store, or a library built from its project (checked, packed, installed; the folder of a project or solution stands for it)\n"
    "  -p <project>  the library of a solution (default: its start project)\n"
    "  -o <folder>   a library is also kept as a package file in the folder\n";

/* `forge install <input> [-p <project>] [-o <folder>]` - exit code 0 installed, 1 not installed (the code does not compile, the package is not one, an import belongs to another
 * package), 2 a wrong command line or an input that is not there */
static int niInstallMain(int argc, char** argv, const char* prelude, const char* storeRoot) {
    const char* input = NULL;
    const char* projectName = NULL;
    const char* output = NULL;
    FcCtx ctx;
    FcCtx* c = &ctx;
    FcBuf err = {0};
    PjOut po;
    volatile int result = 0;
    int i;
    for (i = 2; i < argc; i++) {
        if ((streq0(argv[i], "-p") || streq0(argv[i], "--project")) && i + 1 < argc) projectName = argv[++i];
        else if (streq0(argv[i], "-o") && i + 1 < argc) output = argv[++i];
        else if (argv[i][0] == '-' && argv[i][1]) { fprintf(stderr, "Unknown option '%s' of install.\n%s", argv[i], niUsage); return 2; }
        else if (!input) input = argv[i];
        else { fprintf(stderr, "install takes one package file, project, solution or folder.\n%s", niUsage); return 2; }
    }
    if (!input) { fputs(niUsage, stderr); return 2; }
    fcCtxInit(c);
    fcBufStr(&err, "");
    po.c = c; po.seen = fcListNew(c); po.err = &err;
    FC_TRY(c) {
        const char* file = input;
        bool usage = false;
        if (nbDirExists(input)) {
            const char* why = NULL;
            file = niProjectOfFolder(c, input, &why);
            if (!file) { fcBufFmt(&err, "%s\n", why); result = 2; usage = true; }
        } else if (!nbFileExists(input)) { fcBufFmt(&err, "File not found: %s\n", input); result = 2; usage = true; }
        if (!usage && !pjIsProjectFile(file)) {
            const char* dot = strrchr(file, '.');
            if (!dot || !pjIEq(dot, ".fpk")) { fcBufFmt(&err, "install takes a package file (.fpk), a library project (.fireproj), a solution (.firesln) or a folder with one: %s\n", file); result = 2; usage = true; }
            else {
                /* a package file: into the store as it is (nothing is built, no version is raised) */
                FC_TRY(c) {
                    niInstall(c, storeRoot, file, NULL, NULL, &err);
                } FC_CATCH(c) {
                    if (c->err.kind != FC_ERR_PACKAGE && c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
                    fcBufFmt(&err, "%s\n", c->err.message);
                    result = 1;
                } FC_END_TRY;
                usage = true;
            }
        }
        if (!usage) {
            /* a library project: the standard packages it may import are there (as for build), it is checked and packed into a folder of its own, the package installed */
            PjWorkspace* volatile w = NULL;
            PjLoaded* volatile project = NULL;
            PjPlan* volatile plan = NULL;
            FC_TRY(c) {
                w = pjWorkspaceOpen(c, file);
                project = pjSelectProject(w, projectName);
                plan = pjPlanOrThrow(w, project);
            } FC_CATCH(c) {
                if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
                fcBufFmt(&err, "%s\n", c->err.message);
                result = 2; usage = true;
            } FC_END_TRY;
            if (!usage) {
                const char* volatile work = NULL;
                nsEnsureInstalled(prelude, storeRoot, stderr);
                FC_TRY(c) {
                    const char* bumped;
                    if (project->project->type != PJ_LIBRARY) pjThrow(c, fcFmt(c, "'%s' is a program: only a library is installed (a solution: -p <library>).", project->project->name));
                    bumped = pjAutoVersion(c, plan);   /* (versionAutoIncrement: the next number, written back when the package is in) */
                    const char* folder = output ? output : (work = fcFmt(c, "%sfire-install-%s", nbTempPath(c), nbGuid(c)));
                    const char* package = pjPackLibrary(c, &po, plan, folder, prelude, storeRoot, false);
                    if (output) printf("%s (package, import \"%s\")\n", package, pjImportName(c, plan->project->project));
                    niInstall(c, storeRoot, package, project, bumped, &err);
                } FC_CATCH(c) {
                    if (c->err.kind == FC_ERR_PROJECT || c->err.kind == FC_ERR_PACKAGE) fcBufFmt(&err, "%s\n", c->err.message);
                    else if (c->err.kind == FC_ERR_NATIVE) fcBufFmt(&err, "error E7001: Not supported by the native backend yet: %s\n", c->err.message);
                    else if (pjIsCompileErrorKind(c->err.kind)) pjDescribeErrors(c, &err);
                    else { if (work && nbDirExists(work)) nbDeleteTree(c, work); fcRethrow(c); }
                    result = 1;
                } FC_END_TRY;
                if (work && nbDirExists(work)) nbDeleteTree(c, work);
            }
        }
    } FC_CATCH(c) {
        if (c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "unported: ")) fcBufFmt(&err, "forge-c: %s\n", c->err.message);
        else fcBufFmt(&err, "forge-c: internal: %s\n", c->err.message ? c->err.message : "?");
        result = 2;
    } FC_END_TRY;
    fwrite(err.p, 1, err.len, stderr);
    fcBufFree(&err);
    fcCtxFree(c);
    return result;
}
