/* native/forge/serve_diag.c - the live diagnostics of `forge serve`: the analysis of a document alone or in its
 * project (what the last one found is kept in serve.c),
 * on the frontend (linker.c). The prelude, the other files of the project (each a source of its own,
 * before the document), the libraries the program imports, the preludes of the `#import`s, the document as the last source; parser (the first error),
 * resolver and compiler (all their errors), the type check (warnings lax, errors strict). Only what lies in the document is reported (and the warnings
 * of the libraries, with their path). The natives of the projects as the build has them (project/linkplan.c): the C++ natives of the project and of
 * its libraries from their project files (`projectFile`: project/linkplan.c - the project's own always, a library's when it is imported), a standard
 * library project's own built-in natives (the bridge lists of graphics, windows, reflection). The check of all the files of a
 * project (`checkProject`): svAnalyzeProjectFiles, one analysis of all of them. Runs on the analysis thread (and the check thread): everything in the
 * context of the analysis, nothing shared with the requests. */

typedef struct SvLib {
    FcList* names;        /* the names `#import` finds it by (plan.Libraries) */
    const char* import;   /* ImportName */
    const char* name;     /* the project's name */
    const char* ns;       /* NamespaceOf: NULL for a standard library */
    FcList* requires;     /* names */
    SvFile* files;
    int nfiles;
    const char* projectFile;   /* its .fireproj (its C++ natives), NULL: not known */
    FcList* noWarn;       /* settings.noWarn of the library, NULL: none */
} SvLib;

/* what an analysis read or looked for on the disk (the prelude, the packages, the project files, `#include`d files, resources) and how it was right before:
 * its result is remembered while that did not change */
typedef struct SvSeen { char** paths; int64_t* stamps; int n, cap; } SvSeen;
static int64_t svSeenStamp(const char* path);

/* The widths of a project as its build takes them (linkplan.c pjLink): the settings, before the directive of a source; what its target has, after it. 0: not said. */
typedef struct SvWidths {
    int intWidth, floatWidth, arrayWidth;                          /* settings.intWidth, .floatWidth, .arrayWidth (FC_ARRAY_NATIVE, 32, 64) */
    int targetInt, targetFloat, targetArray, targetWord;           /* of the target of a native build */
} SvWidths;

typedef struct SvAnalysisIn {
    const uint16_t* text;     /* the document */
    int len;
    const char* base;         /* its folder (#include) */
    const char* path;         /* its file (NULL: none) - a source of the project like `others` */
    const SvFile* others;     /* the other files of the project (NULL: none) */
    int nothers;
    const SvLib* libs;
    int nlibs;
    bool hasPlan;             /* a project (with or without libraries) */
    bool strict;
    const char* ownImport;    /* the import name of a library project itself, NULL: none */
    const char* projectFile;  /* the project's .fireproj (its C++ natives), NULL: not known */
    char** defines;           /* the symbols of the project's settings (`#if`), as a build has them */
    int ndefines;
    FcList* noWarn;           /* settings.noWarn of the project, NULL: none */
    SvWidths widths;          /* of the project; no project: only the directives of the text */
    SvSeen* seen;             /* gets what the analysis read (NULL: not asked for) */
} SvAnalysisIn;

typedef struct SvAnalyzer {
    FcCtx* c;
    FcLinker* L;
    const SvAnalysisIn* in;
    FcList* projectImports;   /* the imported libraries' import names */
    const char* preludePath;
    FcDict* nativeLibs;       /* the lower import names of the libraries with C++ natives */
} SvAnalyzer;

static const SvLib* svLibFind(const SvAnalysisIn* in, const char* name) {
    int i, k;
    for (i = 0; i < in->nlibs; i++)
        for (k = 0; k < in->libs[i].names->count; k++) if (svEqIC((const char*)in->libs[i].names->items[k], name)) return &in->libs[i];
    return NULL;
}
static bool svIsOwn(SvAnalyzer* A, const char* name) { return A->in->ownImport && svEqIC(name, A->in->ownImport); }

/* the import of a library of the plan */
static bool svTryImportLibrary(SvAnalyzer* A, const char* name) {
    const SvLib* lib = A->in->hasPlan ? svLibFind(A->in, name) : NULL;
    int i;
    bool known = false;
    if (!lib) return false;
    for (i = 0; i < A->projectImports->count; i++) if (svEqIC((const char*)A->projectImports->items[i], lib->import)) known = true;
    if (!known) fcListAdd(A->c, A->projectImports, (void*)lib->import);
    /* (the C++ of the library comes with it, as in pjLinkDirective) */
    if (A->nativeLibs && fcDictHas(A->nativeLibs, svLowerAscii(A->c, lib->import))) fcSetAdd(&A->L->nativeImports, pjOverlayKey(A->c, lib->import));
    return true;
}

/* the native part of a project file, NULL: none or it cannot be read */
static PjNativePart* svNativePartOf(FcCtx* c, const char* projectFile) {
    PjNativePart* volatile part = NULL;
    if (!projectFile || !*projectFile) return NULL;
    FC_TRY(c) {
        PjLoaded* l = (PjLoaded*)fcAlloc(c, sizeof *l);
        l->project = pjProjectLoad(c, projectFile);
        part = pjNativesResolve(c, l, NULL);
    } FC_CATCH(c) {
        part = NULL;
    } FC_END_TRY;
    return part;
}

/* the natives of the projects as project/linkplan.c has them (the project's and the libraries' C++ natives before
 * the installed packages; the project's own import at once, a library's when it is imported) and a standard library's own built-in natives */
static void svProjectNatives(SvAnalyzer* A) {
    FcCtx* c = A->c;
    FcLinker* L = A->L;
    const SvAnalysisIn* in = A->in;
    FcList* parts = fcListNew(c);
    PjNativePart* own = svNativePartOf(c, in->projectFile);
    int i;
    if (own) fcListAdd(c, parts, own);
    A->nativeLibs = fcDictNew(c, FC_KEY_STR);
    for (i = 0; in->hasPlan && i < in->nlibs; i++) {
        PjNativePart* part = svNativePartOf(c, in->libs[i].projectFile);
        if (!part) continue;
        fcListAdd(c, parts, part);
        fcSetAdd(A->nativeLibs, svLowerAscii(c, in->libs[i].import));
    }
    if (parts->count > 0) {
        FcList* merged = fcListNew(c);
        if (!L->store.loaded) fcStoreLoad(c, &L->store);
        for (i = 0; i < parts->count; i++) fcListAdd(c, merged, pjOverlayImport(c, (const PjNativePart*)parts->items[i], "", false));
        for (i = 0; i < L->store.imports->count; i++) fcListAdd(c, merged, L->store.imports->items[i]);
        L->store.imports = merged;
    }
    if (own) fcSetAdd(&L->nativeImports, pjOverlayKey(c, own->importName));
    /* the natives of the VM that a standard library of an import the compiler knows has (its prelude is the project's own files) */
    if (in->ownImport) {
        const char* lower = svLowerAscii(c, in->ownImport);
        if (streq0(lower, "graphics")) fcRegisterBridge(L, FC_BRIDGE_graphics);
        else if (streq0(lower, "windows")) fcRegisterBridge(L, FC_BRIDGE_windows);
        else if (streq0(lower, "reflection")) fcRegisterBridge(L, FC_BRIDGE_reflection);
    }
}

/* svUnknownHint */
static const char* svUnknownHint(SvAnalyzer* A, const char* name) {
    const SvAnalysisIn* in = A->in;
    FcList* imports;
    FcBuf b = {0};
    int i, k;
    if (!in->hasPlan || in->nlibs == 0) return NULL;
    for (i = 0; i < in->nlibs; i++)
        if (svEqIC(in->libs[i].name, name)) return fcFmt(A->c, "The library '%s' is imported as `#import \"%s\"` (its 'import').", in->libs[i].name, in->libs[i].import);
    imports = fcListNew(A->c);
    for (i = 0; i < in->nlibs; i++) {
        bool dup = false;
        for (k = 0; k < imports->count; k++) if (svEqIC((const char*)imports->items[k], in->libs[i].import)) dup = true;
        if (!dup) fcListAdd(A->c, imports, (void*)in->libs[i].import);
    }
    if (imports->count > 1) qsort(imports->items, (size_t)imports->count, sizeof(void*), fcCmpIgnoreCase);
    fcBufStr(&b, "The libraries the project references are imported as: ");
    for (i = 0; i < imports->count; i++) fcBufFmt(&b, "%s\"%s\"", i ? ", " : "", (const char*)imports->items[i]);
    fcBufChar(&b, '.');
    return fcBufDone(A->c, &b);
}

/* the registry of ProjectDirectives.CreateRegistry: a library of the project (or the project itself) before the extensions */
static void svAnalysisDirective(FcCtx* c, void* state, const char* name, FcList* args, int line, FcList* importNamespaces) {
    SvAnalyzer* A = (SvAnalyzer*)state;
    FcToken* arg = args->count > 0 ? (FcToken*)args->items[0] : NULL;
    if (streq0(name, "import") && arg && arg->type == TT_StringLiteral) {
        const char* hint;
        if (svIsOwn(A, arg->stringValue)) return;
        if (svTryImportLibrary(A, arg->stringValue)) {
            const SvLib* lib = svLibFind(A->in, arg->stringValue);
            if (lib && lib->ns && !fcListHasStr(importNamespaces, lib->ns)) fcListAdd(c, importNamespaces, (void*)lib->ns);
            return;
        }
        hint = svUnknownHint(A, arg->stringValue);
        if (hint) {
            FC_TRY(c) {
                fcLinkerDirective(c, A->L, name, args, line, importNamespaces);
            } FC_CATCH(c) {
                if (c->err.kind == FC_ERR_PRE) c->err.message = fcFmt(c, "%s %s", c->err.message, hint);
                fcRethrow(c);
            } FC_END_TRY;
            return;
        }
    }
    fcLinkerDirective(c, A->L, name, args, line, importNamespaces);
}

static FcProcessed* svPreprocessText(FcCtx* c, const uint16_t* text, int len, const char* folder) {
    uint16_t* copy = (uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(len + 1));
    if (len) memcpy(copy, text, sizeof(uint16_t) * (size_t)len);
    return fcPreprocess(c, copy, len, folder);
}

static const char* svFolderOf(FcCtx* c, const char* path) { return fcDirectoryName(c, fcFullPath(c, ".", path)); }

static bool svIsBlank(const uint16_t* s, int n) { int i; for (i = 0; i < n; i++) if (!fcIsWhiteSpace(s[i])) return false; return true; }

/* svLibraryOrder */
static void svLibVisit(const SvAnalysisIn* in, const char* name, FcDict* visited, FcList* out, FcCtx* c) {
    const SvLib* lib = svLibFind(in, name);
    int i;
    if (!lib || !fcSetAdd(visited, svLowerAscii(c, lib->import))) return;
    for (i = 0; i < lib->requires->count; i++) svLibVisit(in, (const char*)lib->requires->items[i], visited, out, c);
    fcListAdd(c, out, (void*)lib);
}
static FcList* svLibraryOrder(SvAnalyzer* A) {
    FcList* out = fcListNew(A->c);
    FcDict visited;
    int i;
    FcList* names = fcListCopy(A->c, A->projectImports);
    fcDictInit(A->c, &visited, FC_KEY_STR);
    for (i = 0; i < names->count; i++) svLibVisit(A->in, (const char*)names->items[i], &visited, out, A->c);
    return out;
}

typedef struct SvDiagAt { FcDiagnostic* d; int order; } SvDiagAt;
static int svCmpDiagAt(const void* a, const void* b) {
    const SvDiagAt* p = (const SvDiagAt*)a;
    const SvDiagAt* q = (const SvDiagAt*)b;
    int c = strcmp(p->d->file ? p->d->file : "", q->d->file ? q->d->file : "");
    if (c) return c;
    if (p->d->line != q->d->line) return p->d->line < q->d->line ? -1 : 1;
    return p->order - q->order;
}
static void svSortDiags(FcList* l) {
    SvDiagAt* a;
    int i;
    if (l->count < 2) return;
    a = (SvDiagAt*)malloc(sizeof(SvDiagAt) * (size_t)l->count);
    if (!a) fbOutOfMemory();
    for (i = 0; i < l->count; i++) { a[i].d = (FcDiagnostic*)l->items[i]; a[i].order = i; }
    qsort(a, (size_t)l->count, sizeof *a, svCmpDiagAt);
    for (i = 0; i < l->count; i++) l->items[i] = a[i].d;
    free(a);
}

#define SV_OTHER_FILE_BROKEN 0x5EB0

/* the linker of an analysis (no source yet) */
static FcLinker* svAnalyzerNew(FcCtx* c, SvAnalyzer* A, const SvAnalysisIn* in, const char* preludePath, const char* storeRoot) {
    FcLinker* L;
    memset(A, 0, sizeof *A);
    A->c = c;
    A->in = in;
    A->projectImports = fcListNew(c);
    A->preludePath = preludePath;
    L = (FcLinker*)fcAlloc(c, sizeof *L);
    A->L = L;
    L->c = c;
    L->store.root = storeRoot;
    L->directiveIntWidth = L->directiveFloatWidth = FC_NULL_INT;
    L->directiveArrayWidth = 0;
    fcDictInit(c, &L->nativeImports, FC_KEY_STR);
    fcDictInit(c, &L->natives, FC_KEY_STR);
    fcNativesInit(c, &L->registry);
    L->executionMode = 1;
#define FIRE_NATIVE(index, name) fcRegisterNative(L, name);
#include "../tables/natives.def"
#undef FIRE_NATIVE
    fcSetAdd(&L->nativeImports, "print");
    c->collecting = true;
    c->diags->count = 0;
    return L;
}

/* (in the try of the analysis) the symbols, the directives, the natives of the project, the imports the other files make */
static void svAnalyzerStart(SvAnalyzer* A, FcList* extraImports, bool withOthers) {
    FcCtx* c = A->c;
    FcLinker* L = A->L;
    int i;
    fcSymbolsForHost(c, c->symbols);
    for (i = 0; i < A->in->ndefines; i++) {   /* (linkplan.c: the defines of the settings on top of the symbols of the machine) */
        const char* d = A->in->defines[i];
        while (*d == ' ' || *d == '\t') d++;
        if (*d) { size_t n = strlen(d); while (n > 0 && (d[n - 1] == ' ' || d[n - 1] == '\t')) n--; fcSymbolsAdd(c, c->symbols, fcStrN(c, d, n)); }
    }
    c->sharedIncluded = fcListNew(c);
    /* the sources of the project are there already, as in a build (linkplan.c): a file that `#include`s one of them - a test its markup file, which the
     * project lists too - does not get it a second time ("Class 'XBase' is already defined") */
    if (withOthers && A->in->nothers > 0) {
        for (i = 0; i < A->in->nothers; i++) if (!svIsBlank(A->in->others[i].text, A->in->others[i].len)) fcListAdd(c, c->sharedIncluded, (void*)fcFullPath(c, ".", A->in->others[i].path));
        if (A->in->path && A->in->path[0]) fcListAdd(c, c->sharedIncluded, (void*)fcFullPath(c, ".", A->in->path));
    }
    /* the ResourceTable of a build: `new Resource("path")` becomes `new Resource(<id>)` (its parameter is an int) and a path that names no file is the
     * error of its line, as in a build; the files are not read and no model is converted (resourcesNamedOnly) */
    c->resourcePaths = fcListNew(c);
    c->resourceNames = fcListNew(c);
    c->resourcesNamedOnly = true;
    c->directiveHook = svAnalysisDirective;
    c->directiveState = A;
    svProjectNatives(A);
    if (extraImports)
        for (i = 0; i < extraImports->count; i++) {
            const char* name = (const char*)extraImports->items[i];
            if (svIsOwn(A, name)) continue;
            if (svTryImportLibrary(A, name)) continue;
            FC_TRY(c) {
                FcList* keys = fcListNew(c);
                int k;
                fcWithDependencies(L, fcParseImportName(L, name), fcDictNew(c, FC_KEY_STR), keys);
                for (k = 0; k < keys->count; k++) fcSetAdd(&L->nativeImports, keys->items[k]);
            } FC_CATCH(c) {
            } FC_END_TRY;
        }
}

/* (errors are caught by the caller) the files of the libraries the program imports and the preludes of the imports go in after the prelude */
static void svAnalyzerLibraries(SvAnalyzer* A, FcList* processed, FcDict* libraryPaths) {
    FcCtx* c = A->c;
    const SvAnalysisIn* in = A->in;
    FcList* libraryFiles = fcListNew(c);
    FcList* libraryPathList = fcListNew(c);
    int i;
    if (in->hasPlan && A->projectImports->count > 0) {
        FcDict done;
        FcList* order;
        bool more = true;
        FcDict filesOf;   /* import -> FcList of FcProcessed* */
        fcDictInit(c, &done, FC_KEY_STR);
        fcDictInit(c, &filesOf, FC_KEY_STR);
        while (more) {
            more = false;
            order = svLibraryOrder(A);
            for (i = 0; i < order->count; i++) {
                const SvLib* lib = (const SvLib*)order->items[i];
                FcList* files;
                int f, arrayWidth = A->L->directiveArrayWidth;
                if (!fcSetAdd(&done, svLowerAscii(c, lib->import))) continue;
                more = true;
                files = fcListNew(c);
                c->noWarnNow = lib->noWarn;
                for (f = 0; f < lib->nfiles; f++) {
                    FcProcessed* lp = svPreprocessText(c, lib->files[f].text, lib->files[f].len, svFolderOf(c, lib->files[f].path));
                    lp->name = fcFmt(c, "%s/%s", lib->name, fcBaseName(lib->files[f].path));
                    lp->module = lib->import;
                    lp->qualify = lib->ns;
                    fcListAdd(c, files, lp);
                    fcListAdd(c, files, (void*)lib->files[f].path);
                }
                c->noWarnNow = NULL;
                A->L->directiveArrayWidth = arrayWidth;   /* (the setting of the program counts, not one of a library) */
                fcDictPut(&filesOf, svLowerAscii(c, lib->import), files);
            }
        }
        order = svLibraryOrder(A);
        for (i = 0; i < order->count; i++) {
            FcList* files = (FcList*)fcDictGet(&filesOf, svLowerAscii(c, ((const SvLib*)order->items[i])->import));
            int f;
            if (files) for (f = 0; f < files->count; f += 2) { fcListAdd(c, libraryFiles, files->items[f]); fcListAdd(c, libraryPathList, files->items[f + 1]); }
        }
    }
    {
        /* a standard library project of an import the compiler knows is that prelude itself (linkplan.c PJ_WANTS): an import of an installed package that
         * needs it - `#import "ui.code"` in a test of `ui` - does not bring the installed prelude in beside the project's own files */
        const char* own = in->ownImport ? svLowerAscii(c, in->ownImport) : NULL;
        bool builtIn = own && (streq0(own, "graphics") || streq0(own, "windows") || streq0(own, "ui") || streq0(own, "linq") || streq0(own, "reflection"));
        bool had = builtIn && fcDictRemove(&A->L->nativeImports, own);
        fcInsertPreludes(A->L, processed);
        if (had) fcSetAdd(&A->L->nativeImports, own);
    }
    for (i = 0; i < libraryFiles->count; i++) {
        FcProcessed* lp = (FcProcessed*)libraryFiles->items[i];
        fcListInsert(c, processed, 1 + i, lp);
        fcDictPut(libraryPaths, lp->name, libraryPathList->items[i]);
    }
}

/* the diagnostics of a library file under its path (the name of its source is "<project>/<file>") */
static void svLibraryPaths(FcCtx* c, FcList* diagnostics, FcDict* libraryPaths) {
    int i;
    for (i = 0; i < diagnostics->count; i++) {
        FcDiagnostic* d = (FcDiagnostic*)diagnostics->items[i];
        void* path;
        if (d->file && fcDictTry(libraryPaths, d->file, &path)) {
            FcDiagnostic* copy = (FcDiagnostic*)fcAlloc(c, sizeof *copy);
            *copy = *d;
            copy->file = (const char*)path;
            diagnostics->items[i] = copy;
        }
    }
}

/* The width of `int` of the analysis, before its sources are parsed (what an `int[64]` is depends on it); the directives of the sources are read. */
static int svIntWidth(const SvAnalyzer* A) {
    const SvWidths* w = &A->in->widths;
    int width = w->intWidth ? w->intWidth : A->L->directiveIntWidth != FC_NULL_INT ? A->L->directiveIntWidth : w->targetInt ? w->targetInt : 64;
    A->c->wideElems = width < 64;
    return width;
}
/* ... and the other widths, before the names are resolved and the types checked; returns that of `float` */
static int svOtherWidths(const SvAnalyzer* A, int intWidth) {
    const SvWidths* w = &A->in->widths;
    fcSetArrayWidth(A->c, intWidth, w->arrayWidth, A->L->directiveArrayWidth, w->targetArray);
    A->c->programWordWidth = w->targetWord ? w->targetWord : 64;
    return w->floatWidth ? w->floatWidth : A->L->directiveFloatWidth != FC_NULL_INT ? A->L->directiveFloatWidth : w->targetFloat ? w->targetFloat : 64;
}

/* what the type checker says about a line with an error of the resolver follows from that one: it goes (`source`: where a diagnostic without an origin belongs) */
static void svWithoutFollowers(FcCtx* c, FcList* diagnostics, int source) {
    int i, k, n = 0;
    for (i = 0; i < diagnostics->count; i++) {
        const FcDiagnostic* d = (const FcDiagnostic*)diagnostics->items[i];
        bool follows = false;
        for (k = 0; k < c->resolveErrors->count && !follows; k++) {
            const FcError* e = (const FcError*)c->resolveErrors->items[k];
            const char* file = NULL;   /* (of the resolver: the line of the text after the preprocessor; an `#include` moves it) */
            int line = e->source < 0 ? e->line : fcLineOrigin(c, e->source, e->line, NULL, &file);
            follows = line == d->line && streq0(file ? file : "", d->file ? d->file : "") && (e->source < 0 || e->source == (d->origin > 0 ? d->origin - 1 : source));
        }
        if (!follows) diagnostics->items[n++] = diagnostics->items[i];
    }
    diagnostics->count = n;
}
/* does the message name one of the names (`'x'`)? */
static bool svNamesOneOf(const char* message, const FcList* names) {
    int i;
    for (i = 0; i < names->count; i++) {
        const char* name = (const char*)names->items[i];
        size_t n = strlen(name);
        const char* p = message;
        while ((p = strstr(p, name)) != NULL) {
            if (p > message && (p[-1] == '\'' || p[-1] == '.') && (p[n] == '\'' || p[n] == '(' || p[n] == '.')) return true;
            p += n;
        }
    }
    return false;
}
/* The errors the parser went on behind (FcCtx.recovered), and without what only follows from them: what names a declaration that was left out, and the
 * warnings of the member an error is in (it was read only in part). */
static void svWithRecovered(FcCtx* c, FcList* diagnostics, int source) {
    int i, k, n = 0;
    for (i = 0; i < diagnostics->count; i++) {
        const FcDiagnostic* d = (const FcDiagnostic*)diagnostics->items[i];
        bool follows = false;
        for (k = 0; k < c->recovered->count && !follows; k++) {
            const FcRecovered* r = (const FcRecovered*)c->recovered->items[k];
            const char* file;
            if (svNamesOneOf(d->message, r->names)) follows = true;
            else if (r->source == source && r->memberFrom > 0 && d->severity == FC_SEV_WARNING && !d->file && d->line >= fcLineOrigin(c, source, r->memberFrom, NULL, &file) && d->line <= fcLineOrigin(c, source, r->memberTo, NULL, &file)) follows = true;
        }
        if (!follows) diagnostics->items[n++] = diagnostics->items[i];
    }
    diagnostics->count = n;
    for (k = 0, n = 0; k < c->recovered->count && n < 20; k++) {
        const FcRecovered* r = (const FcRecovered*)c->recovered->items[k];
        FcError e = r->error;
        FcList* d;
        if (r->source != source) continue;
        e.file = NULL;
        for (i = 0; i < k; i++) { const FcRecovered* b = (const FcRecovered*)c->recovered->items[i]; if (b->source == source && b->error.line == e.line) break; }
        if (i < k) continue;   /* (one a line: the second follows from the first) */
        d = fcDiagnosticsOf(c, &e, NULL);
        for (i = 0; i < d->count; i++) fcListAdd(c, diagnostics, d->items[i]);
        n++;
    }
}

/* Analyze(source, extraImports, basePath, plan, otherFiles) - not allFiles */
static FcList* svAnalyze(FcCtx* c, const char* preludePath, const char* storeRoot, const SvAnalysisIn* in, FcList* extraImports, bool withOthers) {
    FcList* volatile diagnostics = fcListNew(c);
    FcList* volatile processed = fcListNew(c);
    FcDict* volatile libraryPaths = fcDictNew(c, FC_KEY_STR);
    volatile int documentSource = -1;
    volatile bool otherBroken = false;
    SvAnalyzer A;
    FcLinker* L;
    volatile int i;
    bool hasOthers = withOthers && in->nothers > 0;
    if (svIsBlank(in->text, in->len)) return diagnostics;
    L = svAnalyzerNew(c, &A, in, preludePath, storeRoot);
    FC_TRY(c) {
        const uint16_t* src;
        int len;
        FcProcessed* p;
        FcProcessed** arr;
        FcResolveResult* resolved;
        FcList* program;
        int intWidth, floatWidth;
        const char* volatile cwd = in->base ? in->base : fcFullPath(c, ".", ".");
        svAnalyzerStart(&A, extraImports, hasOthers);
        if (!fcReadSource(c, preludePath, &src, &len)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "cannot read the prelude '%s'", preludePath));
        fcListAdd(c, processed, fcPreprocess(c, src, len, cwd));
        c->noWarnNow = in->noWarn;
        if (hasOthers)
            for (i = 0; i < in->nothers; i++) {
                const SvFile* f = &in->others[i];
                if (svIsBlank(f->text, f->len)) continue;
                FC_TRY(c) {
                    FcProcessed* o;
                    L->ownSource = true;
                    o = svPreprocessText(c, f->text, f->len, svFolderOf(c, f->path));
                    L->ownSource = false;
                    fcDriverOwnSource(L, o);
                    o->name = f->path;
                    fcListAdd(c, processed, o);
                } FC_CATCH(c) {
                    L->ownSource = false;
                } FC_END_TRY;
            }
        L->ownSource = true;
        p = svPreprocessText(c, in->text, in->len, cwd);
        L->ownSource = false;
        fcDriverOwnSource(L, p);
        fcListAdd(c, processed, p);
        c->noWarnNow = NULL;
        svAnalyzerLibraries(&A, processed, libraryPaths);
        documentSource = processed->count - 1;
        c->directiveHook = NULL;
        arr = (FcProcessed**)fcAlloc(c, sizeof(FcProcessed*) * (size_t)processed->count);
        for (i = 0; i < processed->count; i++) arr[i] = (FcProcessed*)processed->items[i];
        intWidth = svIntWidth(&A);
        FC_TRY(c) {
            program = fcParseMultiple(c, arr, processed->count);
        } FC_CATCH(c) {
            if (hasOthers && ((c->err.kind == FC_ERR_PARSE && c->err.file) || c->err.kind == FC_ERR_LEX)) { c->err.kind = FC_ERR_INTERNAL; c->err.source = SV_OTHER_FILE_BROKEN; }
            fcRethrow(c);
        } FC_END_TRY;
        floatWidth = svOtherWidths(&A, intWidth);
        c->resolveAll = true;   /* (an unknown name does not hide what the type checker finds elsewhere) */
        resolved = fcResolve(c, program, &L->natives);
        c->resolveAll = false;
        c->lastSourceOnly = true;   /* (only what lies in the document is reported) */
        {
            FcList* found = fcTypeCheck(c, program, resolved, in->strict, documentSource, documentSource, intWidth, floatWidth, fcNativeReturnTypes(L));
            for (i = 0; i < found->count; i++) fcListAdd(c, diagnostics, found->items[i]);
        }
        if (c->resolveErrors || (c->recovered && c->recovered->count > 0)) {
            if (c->resolveErrors) { c->err = *(const FcError*)c->resolveErrors->items[0]; c->err.list = c->resolveErrors; svWithoutFollowers(c, diagnostics, documentSource); fcRethrow(c); }
        } else {
            /* E6004 (driverwarn.c): a program's - not a library's -, with all its files (not the document alone of a project with other files) */
            if (!in->ownImport && (hasOthers || in->nothers == 0)) fcDriverCheck(c, L, processed, program, resolved, true);
            c->lastSourceOnly = hasOthers;   /* (without other files the errors of the libraries count too, below) */
            fcCompile(c, program, resolved, &L->registry, false);
        }
    } FC_CATCH(c) {
        FcError* e = &c->err;
        if (e->kind == FC_ERR_INTERNAL && e->source == SV_OTHER_FILE_BROKEN) otherBroken = true;
        else if (hasOthers && (e->kind == FC_ERR_RESOLVE || e->kind == FC_ERR_COMPILE)) {
            FcArea area = e->kind == FC_ERR_RESOLVE ? FC_AREA_RESOLVER : FC_AREA_COMPILER;
            if (e->list)
                for (i = 0; i < e->list->count; i++) {
                    const FcError* x = (const FcError*)e->list->items[i];
                    if (x->source < 0 || x->source == documentSource) fcListAdd(c, diagnostics, fcDiagAt(c, x->source, x->line, x->message, FC_SEV_ERROR, fcCodeOf(c, area, x->message), NULL, 0));
                }
            else if (e->source < 0 || e->source == documentSource) fcListAdd(c, diagnostics, fcDiagAt(c, e->source, e->line, e->message, FC_SEV_ERROR, fcCodeOf(c, area, e->message), NULL, 0));
        } else {
            FcList* d = fcDiagnosticsOf(c, e, NULL);
            for (i = 0; i < d->count; i++) fcListAdd(c, diagnostics, d->items[i]);
        }
    } FC_END_TRY;
    c->directiveHook = NULL;
    c->resolveAll = false;
    if (otherBroken) return NULL;   /* the caller analyses the document alone */
    /* Sorted: the warnings of the document (and of the libraries), not those of the other files */
    for (i = 0; i < c->diags->count; i++) {
        FcDiagnostic* w = (FcDiagnostic*)c->diags->items[i];
        bool other = false;
        int k;
        if (w->file && hasOthers) for (k = 0; k < in->nothers; k++) if (strcmp(in->others[k].path, w->file) == 0) other = true;
        if (!other) fcListAdd(c, diagnostics, w);
    }
    svLibraryPaths(c, diagnostics, libraryPaths);
    if (c->recovered && c->recovered->count > 0) svWithRecovered(c, diagnostics, documentSource);
    svSortDiags(diagnostics);
    return diagnostics;
}

static const char* svUnknownClassName(FcCtx* c, const char* m);

/* One analysis of all the files of a project (`checkProject`): the prelude, the libraries, every file of the project as a source of its own (`in->others`,
 * in the order of the project; no document: `in->text` is not read) - parsed, resolved, checked and compiled once, as the build does, instead of once per
 * file with the others around it (which made the check of a project of n files n analyses of all of them). The diagnostics of each file are those it
 * reported in; `owners[k]` is the file of the k-th diagnostic (an index into `in->others`, -1: not of a file of the project - a warning of a library, with
 * its path). NULL when the files do not make one program the way the analysis of a document takes them: a file that does not preprocess, lex or parse,
 * an error that is neither the resolver's nor the compiler's - the caller then analyses file by file as before -, or `stop` said so at one of the safe
 * points between the steps (`cancel` of the check). */
static FcList* svAnalyzeAll(FcCtx* c, const char* preludePath, const char* storeRoot, const SvAnalysisIn* in, FcList* extraImports, int** owners,
    bool (*stop)(void*), void* stopArg) {
    FcList* volatile diagnostics = fcListNew(c);
    FcList* volatile processed = fcListNew(c);
    FcList* volatile own = fcListNew(c);          /* the FcProcessed of each file (NULL: blank) */
    FcDict* volatile libraryPaths = fcDictNew(c, FC_KEY_STR);
    int* volatile fileOfSource = NULL;            /* source -> index into in->others, -1 */
    volatile int firstOwn = -1;
    volatile bool whole = true;
    SvAnalyzer A;
    FcLinker* L;
    volatile int i;
    int* out;
    FcList* kept;
    L = svAnalyzerNew(c, &A, in, preludePath, storeRoot);
    FC_TRY(c) {
        const uint16_t* src;
        int len;
        FcProcessed** arr;
        FcResolveResult* resolved;
        FcList* program;
        int intWidth, floatWidth;
        const char* cwd = in->base ? in->base : fcFullPath(c, ".", ".");
        svAnalyzerStart(&A, extraImports, true);
        if (!fcReadSource(c, preludePath, &src, &len)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "cannot read the prelude '%s'", preludePath));
        fcListAdd(c, processed, fcPreprocess(c, src, len, cwd));
        c->noWarnNow = in->noWarn;
        for (i = 0; i < in->nothers; i++) {
            const SvFile* f = &in->others[i];
            FcProcessed* o;
            if (svIsBlank(f->text, f->len)) { fcListAdd(c, own, NULL); continue; }
            L->ownSource = true;
            o = svPreprocessText(c, f->text, f->len, svFolderOf(c, f->path));   /* (an error: not one program - the caller goes file by file) */
            L->ownSource = false;
            fcDriverOwnSource(L, o);
            o->name = f->path;
            fcListAdd(c, processed, o);
            fcListAdd(c, own, o);
        }
        c->noWarnNow = NULL;
        svAnalyzerLibraries(&A, processed, libraryPaths);
        c->directiveHook = NULL;
        fileOfSource = (int*)fcAlloc(c, sizeof(int) * (size_t)(processed->count + 1));
        for (i = 0; i < processed->count; i++) {
            int k;
            fileOfSource[i] = -1;
            for (k = 0; k < own->count; k++) if (own->items[k] == processed->items[i]) { fileOfSource[i] = k; if (firstOwn < 0) firstOwn = i; break; }
        }
        if (firstOwn < 0) firstOwn = processed->count;
        arr = (FcProcessed**)fcAlloc(c, sizeof(FcProcessed*) * (size_t)processed->count);
        for (i = 0; i < processed->count; i++) arr[i] = (FcProcessed*)processed->items[i];
#define SV_SAFE_POINT() do { if (stop && stop(stopArg)) { fileOfSource = NULL; fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, "cancelled"); } } while (0)
        SV_SAFE_POINT();
        intWidth = svIntWidth(&A);
        program = fcParseMultiple(c, arr, processed->count);
        SV_SAFE_POINT();
        floatWidth = svOtherWidths(&A, intWidth);
        c->resolveAll = true;
        resolved = fcResolve(c, program, &L->natives);
        c->resolveAll = false;
        SV_SAFE_POINT();
        {
            FcList* found = fcTypeCheck(c, program, resolved, in->strict, firstOwn, firstOwn, intWidth, floatWidth, fcNativeReturnTypes(L));
            for (i = 0; i < found->count; i++) fcListAdd(c, diagnostics, found->items[i]);
        }
        SV_SAFE_POINT();
        if (c->resolveErrors) { c->err = *(const FcError*)c->resolveErrors->items[0]; c->err.list = c->resolveErrors; svWithoutFollowers(c, diagnostics, -1); fcRethrow(c); }
        /* E6004 (driverwarn.c): a program's, not a library's */
        if (!in->ownImport) fcDriverCheck(c, L, processed, program, resolved, true);
        fcCompile(c, program, resolved, &L->registry, false);
#undef SV_SAFE_POINT
    } FC_CATCH(c) {
        FcError* e = &c->err;
        L->ownSource = false;
        if (fileOfSource && (e->kind == FC_ERR_RESOLVE || e->kind == FC_ERR_COMPILE)) {
            FcArea area = e->kind == FC_ERR_RESOLVE ? FC_AREA_RESOLVER : FC_AREA_COMPILER;
            if (e->list)
                for (i = 0; i < e->list->count; i++) {
                    const FcError* x = (const FcError*)e->list->items[i];
                    fcListAdd(c, diagnostics, fcDiagAt(c, x->source, x->line, x->message, FC_SEV_ERROR, fcCodeOf(c, area, x->message), NULL, 0));
                }
            else fcListAdd(c, diagnostics, fcDiagAt(c, e->source, e->line, e->message, FC_SEV_ERROR, fcCodeOf(c, area, e->message), NULL, 0));
        } else whole = false;
    } FC_END_TRY;
    c->directiveHook = NULL;
    c->resolveAll = false;
    if (!whole) return NULL;
    for (i = 0; i < c->diags->count; i++) fcListAdd(c, diagnostics, c->diags->items[i]);
    svLibraryPaths(c, diagnostics, libraryPaths);
    /* the file of each: the source it was reported in, else the file it names; a diagnostic in a file of the project names no file (as `diagnose` has it) */
    out = (int*)fcAlloc(c, sizeof(int) * (size_t)(diagnostics->count + 1));
    kept = fcListNew(c);
    for (i = 0; i < diagnostics->count; i++) {
        FcDiagnostic* d = (FcDiagnostic*)diagnostics->items[i];
        int k, file = -1;
        if (d->origin > 0 && d->origin - 1 < processed->count) file = fileOfSource[d->origin - 1];
        /* (an error in a source of a library: `diagnose` does not report it either) */
        if (file < 0 && d->origin > 0 && d->severity != FC_SEV_WARNING) continue;
        if (file < 0 && d->file) for (k = 0; k < in->nothers && file < 0; k++) if (strcmp(in->others[k].path, d->file) == 0) file = k;
        if (file >= 0 && d->file && strcmp(in->others[file].path, d->file) == 0) {
            FcDiagnostic* copy = (FcDiagnostic*)fcAlloc(c, sizeof *copy);
            *copy = *d;
            copy->file = NULL;
            d = copy;
        }
        out[kept->count] = file;
        fcListAdd(c, kept, d);
    }
    *owners = out;
    return kept;
}

/* AnalyzeInProject for all the files at once (svAnalyzeAll with the imports of every file; an "unknown class" that a file of the project declares is
 * dropped, as svAnalyzeInProject does); NULL: file by file (or stopped) */
static FcList* svAnalyzeProjectFiles(FcCtx* c, SvLang* own, const char* preludePath, const char* storeRoot, const SvAnalysisIn* in, int** owners,
    bool (*stop)(void*), void* stopArg) {
    FcList* imports = fcListNew(c);
    FcList* diagnostics;
    FcList* kept;
    FcDict known;
    int* keptOwners;
    int i, k;
    bool any = false;
    for (i = 0; i < in->nothers; i++) {
        FcList* names;
        if (svIsBlank(in->others[i].text, in->others[i].len)) continue;
        names = svFindImportNames(c, in->others[i].text, in->others[i].len);
        for (k = 0; k < names->count; k++) {
            bool dup = false;
            int q;
            for (q = 0; q < imports->count; q++) if (svEqIC((const char*)imports->items[q], (const char*)names->items[k])) dup = true;
            if (!dup) fcListAdd(c, imports, names->items[k]);
        }
    }
    diagnostics = svAnalyzeAll(c, preludePath, storeRoot, in, imports, owners, stop, stopArg);
    if (!diagnostics || diagnostics->count == 0 || in->nothers < 2) return diagnostics;
    for (i = 0; i < diagnostics->count; i++) if (svUnknownClassName(c, ((FcDiagnostic*)diagnostics->items[i])->message)) any = true;
    if (!any) return diagnostics;
    fcDictInit(c, &known, FC_KEY_STR);
    for (i = 0; i < in->nothers; i++) {
        SvIndex* x;
        if (svIsBlank(in->others[i].text, in->others[i].len)) continue;
        x = svIndexNew(own, in->others[i].text, in->others[i].len);
        svFindUsings(x);
        svHarvest(x);
        FC_DICT_EACH(&x->classes, e) { SvClass* kl = (SvClass*)e->value; fcSetAdd(&known, fcStr(c, kl->name)); fcSetAdd(&known, fcStr(c, kl->simpleName)); }
        FC_DICT_EACH(&x->enumMembers, e) { fcSetAdd(&known, fcStr(c, (const char*)e->key)); fcSetAdd(&known, fcStr(c, svAfterLastDot((const char*)e->key))); }
        svIndexFree(own, x);
    }
    if (fcDictCount(&known) == 0) return diagnostics;
    kept = fcListNew(c);
    keptOwners = (int*)fcAlloc(c, sizeof(int) * (size_t)(diagnostics->count + 1));
    for (i = 0; i < diagnostics->count; i++) {
        FcDiagnostic* d = (FcDiagnostic*)diagnostics->items[i];
        const char* name = svUnknownClassName(c, d->message);
        if (name && fcDictHas(&known, name)) continue;
        keptOwners[kept->count] = (*owners)[i];
        fcListAdd(c, kept, d);
    }
    *owners = keptOwners;
    return kept;
}

/* "Unknown class 'X'" & co.: the name, NULL for another message */
static const char* svUnknownClassName(FcCtx* c, const char* m) {
    static const char* const heads[] = { "Unknown class '", "Unknown type '", "Unknown exception type '" };
    size_t i;
    for (i = 0; i < sizeof heads / sizeof heads[0]; i++)
        if (fcStartsWith(m, heads[i])) {
            const char* a = m + strlen(heads[i]);
            const char* b = strchr(a, '\'');
            if (b && b > a) return fcStrN(c, a, (size_t)(b - a));
        }
    if (m[0] == '\'') {
        const char* a = m + 1;
        const char* b = strchr(a, '\'');
        if (b && b > a && fcStartsWith(b, "' of class '")) {
            const char* d = strchr(b + 12, '\'');
            if (d && d > b + 12 && fcStartsWith(d, "' is neither a known class nor a known interface")) return fcStrN(c, a, (size_t)(b - a));
        }
    }
    return NULL;
}

/* a diagnostic into another context */
static FcDiagnostic* svCopyDiag(FcCtx* out, const FcDiagnostic* d) {
    FcDiagnostic* r = (FcDiagnostic*)fcAlloc(out, sizeof *r);
    *r = *d;
    r->message = fcStr(out, d->message);
    r->code = fcStr(out, d->code);
    r->file = fcStr(out, d->file);
    return r;
}

/* FcCtx.fileSeen: the path with its stamp now */
typedef struct SvSeenFile { const char* path; int64_t stamp; } SvSeenFile;
static void svFileSeen(FcCtx* c, const char* path) {
    SvSeenFile* f = (SvSeenFile*)fcAlloc(c, sizeof *f);
    f->path = fcStr(c, path);
    f->stamp = svSeenStamp(path);
    fcListAdd(c, c->filesSeen, f);
}
static void svSeenAdd(SvSeen* seen, const FcList* files) {
    int i;
    for (i = 0; i < files->count; i++) {
        const SvSeenFile* f = (const SvSeenFile*)files->items[i];
        size_t n = strlen(f->path) + 1;
        if (seen->n == seen->cap) {
            seen->cap = seen->cap ? seen->cap * 2 : 64;
            seen->paths = (char**)realloc(seen->paths, sizeof(char*) * (size_t)seen->cap);
            seen->stamps = (int64_t*)realloc(seen->stamps, sizeof(int64_t) * (size_t)seen->cap);
            if (!seen->paths || !seen->stamps) fbOutOfMemory();
        }
        if (!(seen->paths[seen->n] = (char*)malloc(n))) fbOutOfMemory();
        memcpy(seen->paths[seen->n], f->path, n);
        seen->stamps[seen->n++] = f->stamp;
    }
}
static void svSeenFree(SvSeen* seen) {
    int i;
    for (i = 0; i < seen->n; i++) free(seen->paths[i]);
    free(seen->paths); free(seen->stamps);
    memset(seen, 0, sizeof *seen);
}
static bool svSeenSame(const SvSeen* seen) {
    int i;
    for (i = 0; i < seen->n; i++) if (svSeenStamp(seen->paths[i]) != seen->stamps[i]) return false;
    return true;
}

/* one Analyze in a context of its own (the parser keeps state on the context); NULL: another file of the project cannot be read */
/* Is an error said about a `.` whose name stands on the next line (`p.` being typed above `print(x)`)? Then the two lines are no one statement. */
static bool svOpenDotAtFault(FcCtx* c, const FcList* found) {
    int i, k;
    for (k = 0; k < c->openDots->count; k++) {
        const FcOpenDot* o = (const FcOpenDot*)c->openDots->items[k];
        const char* file = NULL;
        int from = fcLineOrigin(c, o->source, o->line, NULL, &file), to = fcLineOrigin(c, o->source, o->nameLine, NULL, &file);
        if (file) continue;
        for (i = 0; i < found->count; i++) {
            const FcDiagnostic* d = (const FcDiagnostic*)found->items[i];
            if (d->severity == FC_SEV_ERROR && !d->file && d->line >= from && d->line <= to) return true;
        }
    }
    return false;
}
static FcList* svAnalyzeOnce(FcCtx* out, const char* preludePath, const char* storeRoot, const SvAnalysisIn* in, FcList* extraImports, bool withOthers, bool splitDots) {
    FcCtx* w = svNewCtx();
    FcList* found;
    FcList* r = NULL;
    int i;
    if (in->seen) { w->filesSeen = fcListNew(w); w->fileSeen = svFileSeen; }
    w->recovered = fcListNew(w);   /* (an error does not hide the others) */
    w->openDots = fcListNew(w);
    w->splitDots = splitDots;
    found = svAnalyze(w, preludePath, storeRoot, in, extraImports, withOthers);
    if (in->seen) svSeenAdd(in->seen, w->filesSeen);
    if (found && !splitDots && svOpenDotAtFault(w, found)) {
        svFreeCtx(w);
        return svAnalyzeOnce(out, preludePath, storeRoot, in, extraImports, withOthers, true);
    }
    if (found) {
        r = fcListNew(out);
        for (i = 0; i < found->count; i++) fcListAdd(out, r, svCopyDiag(out, (const FcDiagnostic*)found->items[i]));
    }
    svFreeCtx(w);
    return r;
}

/* AnalyzeInProject (or Analyze alone without other files) */
static FcList* svAnalyzeInProject(FcCtx* c, SvLang* own, const char* preludePath, const char* storeRoot, const SvAnalysisIn* in) {
    FcList* importsElsewhere = fcListNew(c);
    FcList* diagnostics;
    FcDict known;
    FcList* kept;
    int i, k;
    bool any = false;
    for (i = 0; i < in->nothers; i++) {
        FcList* names;
        if (svIsBlank(in->others[i].text, in->others[i].len)) continue;
        names = svFindImportNames(c, in->others[i].text, in->others[i].len);
        for (k = 0; k < names->count; k++) {
            bool dup = false;
            int q;
            for (q = 0; q < importsElsewhere->count; q++) if (svEqIC((const char*)importsElsewhere->items[q], (const char*)names->items[k])) dup = true;
            if (!dup) fcListAdd(c, importsElsewhere, names->items[k]);
        }
    }
    diagnostics = svAnalyzeOnce(c, preludePath, storeRoot, in, importsElsewhere, true, false);
    if (!diagnostics) diagnostics = svAnalyzeOnce(c, preludePath, storeRoot, in, importsElsewhere, false, false);   /* OtherFileBroken: the document alone */
    if (diagnostics->count == 0 || in->nothers == 0) return diagnostics;
    for (i = 0; i < diagnostics->count; i++) if (svUnknownClassName(c, ((FcDiagnostic*)diagnostics->items[i])->message)) any = true;
    if (!any) return diagnostics;
    fcDictInit(c, &known, FC_KEY_STR);
    for (i = 0; i < in->nothers; i++) {
        SvIndex* x;
        if (svIsBlank(in->others[i].text, in->others[i].len)) continue;
        x = svIndexNew(own, in->others[i].text, in->others[i].len);
        svFindUsings(x);
        svHarvest(x);
        FC_DICT_EACH(&x->classes, e) { SvClass* kl = (SvClass*)e->value; fcSetAdd(&known, fcStr(c, kl->name)); fcSetAdd(&known, fcStr(c, kl->simpleName)); }
        FC_DICT_EACH(&x->enumMembers, e) { fcSetAdd(&known, fcStr(c, (const char*)e->key)); fcSetAdd(&known, fcStr(c, svAfterLastDot((const char*)e->key))); }
        svIndexFree(own, x);
    }
    if (fcDictCount(&known) == 0) return diagnostics;
    kept = fcListNew(c);
    for (i = 0; i < diagnostics->count; i++) {
        FcDiagnostic* d = (FcDiagnostic*)diagnostics->items[i];
        const char* name = svUnknownClassName(c, d->message);
        if (!(name && fcDictHas(&known, name))) fcListAdd(c, kept, d);
    }
    return kept;
}
