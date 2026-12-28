/* native/forge/project/frame.c - the frame of a script (docs/spec/SANDBOX.md "The frame", docs/spec/AUTOMATION.md section 4): the file `fire run --frame=<file>` reads
 * (native/vm/vm_frame.c), made in a folder the script cannot write to. */

/* The standard packages whose natives run in a frame without a question: they ask the VM for every file, host and program (or the VM asks for them), or they touch
 * nothing outside of the process. The others - a database, windows, pictures, devices, sound, another VM - need an entry in `needs`. */
static const char* const nfPackages[] = { "fire-io", "fire-filesystem", "fire-net", "fire-tls", "fire-process", "fire-console", "fire-time", "fire-compression", "fire-hash", NULL };

/* Is the installed package the one of Source/ next to forge? By the hash of its project, never by its name alone: a package of a third party can call itself anything. */
static bool nfIsStandard(FcCtx* c, PjWorkspace* source, const NsStamps* stamps, const char* storeRoot, const FcPkgImport* pi) {
    const char* known;
    int i;
    for (i = 0; nfPackages[i]; i++) if (streq0(nfPackages[i], pi->packageName)) break;
    if (!nfPackages[i] || pi->overlay || !source) return false;
    if (!streq0(fcFullPath(c, ".", pi->dir), fcFullPath(c, ".", nbCombine(c, storeRoot, pi->packageName)))) return false;
    known = nsStampOf(stamps, pi->packageName);
    for (i = 0; known && i < source->members->count; i++) {
        const PjLoaded* p = (const PjLoaded*)source->members->items[i];
        if (streq0(p->project->name, pi->packageName)) return streq0(known, nsHashOf(c, p));
    }
    return false;
}
/* The lines `native <file>` for a linked program: the libraries of its standard packages (nvEnsureLibraries has built them). */
static void nfNatives(FcCtx* c, FcLinked* linked, FcStore* store, const char* storeRoot, FcBuf* out) {
    const char* solution = nbCombine(c, nbCombine(c, nbBaseDirectory, "Source"), "Packages.firesln");
    PjWorkspace* source = nbFileExists(solution) ? pjWorkspaceOpen(c, solution) : NULL;
    NsStamps stamps = nsLoadStamps(c, storeRoot);
    FcDict* cache = fcDictNew(c, FC_KEY_PTR);
    FC_DICT_EACH(linked->nativeImports, e) {
        FcPkgImport* pi;
        const char* library;
        if (!fcStartsWith((const char*)e->key, "pkg:")) continue;
        pi = fcStoreFindKey(c, store, (const char*)e->key);
        if (!pi || !pi->hasNative || !pi->packageName || !nfIsStandard(c, source, &stamps, storeRoot, pi)) continue;
        library = nlLocate(c, cache, store, fgInstalledImport(c, cache, pi));
        if (library) fcBufFmt(out, "native %s\n", fcFullPath(c, ".", library));
    }
}
/* the libraries of a script (tools/automation.c), a line each: `standard` or `other`, the package, its import, the file */
static void nfNativeTable(FcCtx* c, FcLinked* linked, FcStore* store, const char* storeRoot, const FcList* libraries, FcBuf* out) {
    const char* solution = nbCombine(c, nbCombine(c, nbBaseDirectory, "Source"), "Packages.firesln");
    PjWorkspace* source = nbFileExists(solution) ? pjWorkspaceOpen(c, solution) : NULL;
    NsStamps stamps = nsLoadStamps(c, storeRoot);
    FcDict* cache = fcDictNew(c, FC_KEY_PTR);
    FcList* said = fcListNew(c);
    int i;
    FC_DICT_EACH(linked->nativeImports, e) {
        FcPkgImport* pi;
        const char* library;
        if (!fcStartsWith((const char*)e->key, "pkg:")) continue;
        pi = fcStoreFindKey(c, store, (const char*)e->key);
        if (!pi || !pi->hasNative) continue;
        library = nlLocate(c, cache, store, fgInstalledImport(c, cache, pi));
        if (!library) continue;
        library = fcFullPath(c, ".", library);
        fcListAdd(c, said, (void*)library);
        fcBufFmt(out, "%s\t%s\t%s\t", nfIsStandard(c, source, &stamps, storeRoot, pi) ? "standard" : "other", pi->packageName ? pi->packageName : pi->name, pi->name);
        fcOut8(out, library);
        fcBufChar(out, '\n');
    }
    for (i = 0; i < libraries->count; i++) {   /* (the library of graphics and windows, the VM of the package script) */
        const char* library = fcFullPath(c, ".", (const char*)libraries->items[i]);
        if (fcListHasStr(said, library)) continue;
        fcBufFmt(out, "other\t%s\t%s\t", pjStem(c, library), fcDictHas(linked->nativeImports, "graphics") ? "graphics" : "script");
        fcOut8(out, library);
        fcBufChar(out, '\n');
    }
}
/* The frame `given` (its lines, without the natives and the folder for temporary files) for a program, into <folder>/frame; its path. The temporary folder is <folder>/temp. */
static const char* nfWrite(FcCtx* c, const char* given, FcLinked* linked, FcStore* store, const char* storeRoot, const char* folder) {
    const char* file = nbCombine(c, folder, "frame");
    const char* temp = nbCombine(c, folder, "temp");
    const char* text = fgReadText(c, given);
    FcBuf b = {0};
    nbMkdirs(c, temp);
    fcBufStr(&b, text);
    if (b.len && b.p[b.len - 1] != '\n') fcBufStr(&b, "\n");
    fcBufFmt(&b, "temp %s\n", fcFullPath(c, ".", temp));
    nfNatives(c, linked, store, storeRoot, &b);
    nbWriteBytes(c, file, b.p, b.len);
    fcBufFree(&b);
    return file;
}
