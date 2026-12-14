/* native/forge/driverwarn.c - the warning E6004: a program imports a package with device drivers and adds none of them (docs/devices/README.md
 * "Drivers in packages", docs/tools/errors.md, DECISIONS "Nachtrag 14.12.2026 (7)").
 *
 * A library lists the drivers it offers in its project (`"drivers": ["UsbDriver"]`, the import's `drivers` in package.json; the store reads them,
 * linker.c fcStoreLoadCore). Importing it registers nothing: the program calls `DeviceManager.AddDriver(new UsbDriver())`. A program that imports such a
 * package and makes none of its drivers gets a warning at the `#import` line - lax and strict alike, the build goes on.
 *
 * The rule (static, over the whole linked program): the package is "used" when somewhere in the program - its own files, the libraries of the project, the
 * other packages it imports, but not the driver package itself - a `new C(...)` makes a class C of the package or a class derived from one. That holds for
 * `AddDriver(new UsbDriver())`, for a driver kept in a variable or a field and added later, for a subclass of the driver, for a library that adds the driver
 * for the program - and for a program that uses the package directly, without the device framework (`new Gpio.Pin("sim", 1)`, `new I2c.Bus("sim")`: those
 * need no driver), also through a static member of such a class (`Gpio.Board.Chips()`, written with the class's name). A driver obtained otherwise
 * (`Reflect.New`, a native) is not seen: the warning stays (it is only a warning; there is no switch to silence it).
 *
 * Only for programs (a single file, a project of type app/console/gui), not for a library project (it may import the package for its types and leave the
 * registration to the program); only the `#import`s of the program's own files count - a package imported by a library or by another package (`requires`)
 * is not the program's choice. One warning per package, at its first `#import`. */

typedef struct FcDriverImport { const char* name; int line; FcProcessed* source; } FcDriverImport;

/* (linker.c, linkplan.c, serve_diag.c: the `#import` of a package by a source of the program itself) */
static void fcDriverNoteImport(FcLinker* L, const char* name) {
    FcDriverImport* d;
    if (!L->ownSource || !name) return;
    if (!L->driverImports) L->driverImports = fcListNew(L->c);
    d = (FcDriverImport*)fcAlloc(L->c, sizeof *d);
    d->name = name;
    d->line = L->c->directiveLine;
    fcListAdd(L->c, L->driverImports, d);
}
/* after a source of the program is preprocessed: the imports just noted are of it */
static void fcDriverOwnSource(FcLinker* L, FcProcessed* p) {
    int i;
    if (!L->driverImports) return;
    for (i = 0; i < L->driverImports->count; i++) {
        FcDriverImport* d = (FcDriverImport*)L->driverImports->items[i];
        if (!d->source) d->source = p;
    }
}

typedef struct FcDriverScan { FcCtx* c; FcResolveResult* r; const char* module; FcList* made; FcList* madeModules; } FcDriverScan;
static bool fcDriverKnown(void* self, const char* name) { return fcDictHas(((FcResolveResult*)self)->classes, name); }
/* the dotted name an expression spells (`Gpio.Board`: a member of an identifier), NULL: none */
static const char* fcDriverDotted(FcCtx* c, const FcExpr* e) {
    const char* left;
    if (e->kind == EK_IdentifierExpr) return ((const FcIdentifierExpr*)e)->name;
    if (e->kind != EK_MemberExpr || !((const FcMemberExpr*)e)->target) return NULL;
    left = fcDriverDotted(c, ((const FcMemberExpr*)e)->target);
    return left ? fcFmt(c, "%s.%s", left, ((const FcMemberExpr*)e)->name) : NULL;
}
static void fcDriverVisit(void* self, FcNodeTag tag, void* node) {
    FcDriverScan* s = (FcDriverScan*)self;
    FcKnown known;
    const FcNewExpr* n;
    const char* name;
    if (tag != FN_EXPR) return;
    if (((FcExpr*)node)->kind == EK_MemberExpr && ((FcMemberExpr*)node)->target) {
        /* a static member of a class of the package (`Gpio.Board.Chips()`): the program uses the package directly */
        name = fcDriverDotted(s->c, ((FcMemberExpr*)node)->target);
        if (name && fcDictHas(s->r->classes, name)) { fcListAdd(s->c, s->made, (void*)name); fcListAdd(s->c, s->madeModules, (void*)s->module); }
        return;
    }
    if (((FcExpr*)node)->kind != EK_NewExpr) return;
    n = (const FcNewExpr*)node;
    if (!n->classRef || !n->classRef->baseName) return;
    known.fn = fcDriverKnown; known.self = s->r;
    name = fcTrResolveBaseName(s->c, n->classRef, known);
    if (!fcDictHas(s->r->classes, name)) return;
    fcListAdd(s->c, s->made, (void*)name);
    fcListAdd(s->c, s->madeModules, (void*)s->module);
}
static const char* fcDriverModuleOf(FcList* processed, int source) {
    return source >= 0 && source < processed->count ? ((FcProcessed*)processed->items[source])->module : NULL;
}
/* `name` or one of its base classes (as the program declares them) is a class of the module `key` */
static bool fcDriverOfModule(FcCtx* c, FcResolveResult* r, FcList* processed, const char* name, const char* key) {
    int depth;
    for (depth = 0; name && depth < 64; depth++) {
        const FcClassDecl* cls = (const FcClassDecl*)fcDictGet(r->classes, name);
        const char* next = NULL;
        int i;
        if (!cls || cls->h.kind != SK_ClassDecl) return false;
        if (streq0(fcDriverModuleOf(processed, cls->h.source), key)) return true;
        for (i = 0; cls->baseRefs && i < cls->baseRefs->count && !next; i++) {
            FcKnown known;
            const char* b;
            known.fn = fcDriverKnown; known.self = r;
            b = fcTrResolveBaseName(c, (const FcTypeRef*)cls->baseRefs->items[i], known);
            if (fcDictHas(r->classes, b) && ((const FcStmt*)fcDictGet(r->classes, b))->kind == SK_ClassDecl) next = b;
        }
        name = next;
    }
    return false;
}
/* the class of a driver as the manifest names it ("UsbDriver", "Kit.OtherDriver"): a class declared in the package's sources whose name is it, or ends
 * with "." and its last part (as the driver agent finds it); NULL: the package does not declare it */
static const char* fcDriverClass(FcCtx* c, FcResolveResult* r, FcList* processed, const char* key, const char* driver) {
    const char* last = strrchr(driver, '.');
    const char* tail = fcFmt(c, ".%s", last ? last + 1 : driver);
    const char* found = NULL;
    if (fcDictHas(r->classes, driver)) {
        const FcStmt* s = (const FcStmt*)fcDictGet(r->classes, driver);
        if (streq0(fcDriverModuleOf(processed, s->source), key)) return driver;
    }
    FC_DICT_EACH(r->classes, e) {
        const char* name = (const char*)e->key;
        size_t n = strlen(name), t = strlen(tail);
        const FcStmt* s = (const FcStmt*)e->value;
        if (s->kind != SK_ClassDecl || !streq0(fcDriverModuleOf(processed, s->source), key)) continue;
        if (n > t && strcmp(name + n - t, tail) == 0 && (!found || strcmp(name, found) < 0)) found = name;
    }
    return found;
}

/* the check: after the type check of a program (not of a library); the warnings go to the collector. withFile: the warning names the file of the
 * `#import` (a project, forge serve with the other files of a project; a single file is named by none, as the warnings of the type checker) */
static void fcDriverCheck(FcCtx* c, FcLinker* L, FcList* processed, FcList* program, FcResolveResult* resolved, bool withFile) {
    FcDriverScan scan;
    FcDict* done;
    int i, k, m;
    bool scanned = false;
    if (!c->collecting || !L->driverImports || L->driverImports->count == 0 || !resolved || !resolved->classes) return;
    done = fcDictNew(c, FC_KEY_STR);
    memset(&scan, 0, sizeof scan);
    for (i = 0; i < L->driverImports->count; i++) {
        const FcDriverImport* d = (const FcDriverImport*)L->driverImports->items[i];
        FcPkgImport* pi = fcStoreFindImport(c, &L->store, d->name);
        const char* key;
        FcList* classes;
        FcBuf names = {0};
        bool added = false;
        int source = -1;
        if (!pi || !pi->drivers || !d->source) continue;
        key = fcImportKey(c, pi);
        if (!fcSetAdd(done, key)) continue;
        for (k = 0; k < processed->count; k++) if (processed->items[k] == d->source) source = k;
        if (source < 0) continue;
        if (!scanned) {
            scan.c = c; scan.r = resolved; scan.made = fcListNew(c); scan.madeModules = fcListNew(c);
            for (k = 0; k < program->count; k++) {
                FcStmt* s = (FcStmt*)program->items[k];
                scan.module = fcDriverModuleOf(processed, s->source);
                fcWalkStmt(s, fcDriverVisit, &scan);
            }
            scanned = true;
        }
        classes = fcListNew(c);
        for (k = 0; k < pi->drivers->count; k++) {
            const char* cls = fcDriverClass(c, resolved, processed, key, (const char*)pi->drivers->items[k]);
            if (cls) fcListAdd(c, classes, (void*)cls);
        }
        if (classes->count == 0) continue;   /* (the package declares none of them: nothing to say) */
        for (m = 0; m < scan.made->count && !added; m++) {
            if (streq0((const char*)scan.madeModules->items[m], key)) continue;   /* (the package's own `new`s do not register anything for the program) */
            if (fcDriverOfModule(c, resolved, processed, (const char*)scan.made->items[m], key)) added = true;
        }
        if (added) continue;
        fcBufStr(&names, "");
        for (k = 0; k < pi->drivers->count; k++) fcBufFmt(&names, "%s%s", k ? ", " : "", (const char*)pi->drivers->items[k]);
        fcCollect(c, fcDiagAt(c, source, d->line,
            fcFmt(c, "The package '%s' has device drivers (%s), but the program adds none of them: DeviceManager.AddDriver(new %s()) - importing a package registers no driver",
                pi->name, fcBufDone(c, &names), (const char*)pi->drivers->items[0]),
            FC_SEV_WARNING, "E6004", withFile ? ((FcProcessed*)processed->items[source])->name : NULL, 0));
    }
}
