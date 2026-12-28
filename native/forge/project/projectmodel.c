/* native/forge/project/projectmodel.c - the model of projects and solutions (docs/tools/projects.md): the project with its references, natives,
 * type of output, import name and checks, the solution, the settings (merged from the solution and the project, their paths made absolute, the stripping as
 * text), publishing and build actions, and where the output goes (folder, program path, tag of the mode). A file is read tolerantly (property names in any case,
 * comments, trailing commas, the last property of a name wins): json.c parses, the structs are filled here. Writing the files is
 * the IDE's; forge only writes a version it counted up (`versionAutoIncrement`). */

/* ---- the model ---- */
typedef struct PjSettings {
    const char* subsystem; const char* mode; int floatWidth; int intWidth;   /* FC_NULL_INT: not set */
    int arrayWidth;                /* `#arraywidth`: 0 not set, FC_ARRAY_NATIVE, 32, 64 (FC_ARRAY_BAD: something else) */
    const char* name; const char* codename; const char* description; const char* author; const char* license; const char* comments; const char* icon;
    const char* version; const char* fileVersion;
    FcList* defines;               /* NULL: not set */
    FcList* noWarn;                /* the codes of the warnings that are not reported for the sources of the project (docs/tools/warnings.md); NULL: not set */
    const char* engine; const char* target; const char* toolchain; const char* linkage; const char* stripping; const char* optimize; const char* output;
    const char* typeChecking; const char* globalJobs; const char* stackTrace;
    const char* memoryReserve;     /* "auto", a size, "none": the reserve for the OutOfMemoryException (linker.c fcMemoryReserveParse) */
    const char* stackGuard;        /* "auto", "on", "off": the native stack guard (linker.c fcLinkStackGuard) */
    FcList* resources;             /* (never in a file: of a build script) pairs, a name and the full path of the file; NULL: none */
    FcList* arguments;             /* NULL: not set */
    const char* port; int baud;
    const char* markupBinding;     /* "lax" or "strict": the binding mode of the markup (.fxml) - how a converter of a class (Parse/TryParse) treats a text it cannot read; not set: the one of typeChecking */
    const char* windowClass;       /* "shared" (the default: the program's name) or "instance" (the name and two random numbers) - Window.DefaultClass */
    const char* versionAutoIncrement;   /* "build" or "patch": publish and pack raise that number of `version` and write it back (pjAutoVersion) */
    const char* defaultNamespace;       /* the namespace of new code files (`forge new`, spark); not set: the name of the project (pjDefaultNamespace) */
} PjSettings;

typedef struct PjReference { const char* project; const char* package; const char* version; } PjReference;
static bool pjRefIsProject(const PjReference* r) { return r->project && *r->project; }

/* ProjectNative (the part `native` of a project file): NULL lists are not set */
typedef struct PjNative {
    FgSrcList* sources; const char* language; FcList* platformSources /* FgKeyed (FgSrcList*) */; FcList* platforms; FcList* linkLibraries /* FgKeyed (FcList*) */;
    FcList* functions /* FgPkgFn* */; FcList* bridge; FcList* exceptions; int threadSafe /* -1: not set */; const char* reset; const char* capability; FcList* uses /* FgNativeUse* */;
    FgSrcList* headers; int discover /* -1: not set */;
    FgSrcList* units;   /* (`units`: C files compiled on their own - forge-c, D8) */
} PjNative;

typedef struct PjPublish { bool enabled; bool enabledGiven; FcList* targets; const char* engine; const char* mode; const char* target; const char* toolchain; int clean /* -1 */; } PjPublish;

/* `automation` of a project or a solution (docs/tools/automation.md): its scripts, the libraries only they use, and what they need beyond their frame */
typedef struct PjNeed { const char* kind; const char* value; const char* why; } PjNeed;
typedef struct PjAutomation {
    const char* build; const char* publish;   /* NULL: automation/build.fire, automation/publish.fire where they are; "": none */
    FcList* references;                       /* PjReference* */
    FcList* needs;                            /* PjNeed*, in the order of the file */
    FcList* problems;                         /* of the reading (an entry that is not known) */
} PjAutomation;

/* a file type of the program (`fileTypes`, docs/tools/projects.md "File types"): its extensions (with the dot), its MIME type, its name, its icon for Linux
 * (`icon`: a .png or .ico, a full path; of a list the first .png, else the first .ico; NULL: none) and for Windows (`winIcon`: of the list the first .ico,
 * else the first .png - wrapped into an icon group), the type it is a kind of (sub-class-of; NULL: none), whether the program is only offered for it
 * (`openWithOnly`: a type the system knows already - not declared, not made the program's default), and what the program and Windows know it by: `id` (the
 * key of the type; NULL: the first extension without the dot), `progId` (the ProgID on Windows; NULL: <project name>.<id>), `iconId` (the ID of its icon
 * group in the program on Windows, `program.exe,-<ID>`; 0: not set - 101 + its index when it has an icon) and `group` (where a program shows it; NULL: none).
 * pjFileTypeId / pjFileTypeProgId / pjFileTypeIconId give the values with their defaults. */
typedef struct PjFileType {
    FcList* extensions; const char* mimeType; const char* name; const char* icon; const char* winIcon; const char* subClassOf; bool openWithOnly;
    const char* id; const char* progId; int iconId; const char* group;
} PjFileType;

typedef struct PjProject {
    int format; const char* name; int type /* 0 exe, 1 library */; const char* import; FcList* files; FcList* exclude; const char* entry; FcList* references /* PjReference* */;
    PjSettings* settings; PjNative* native; bool standard; FcList* drivers; const char* notes; int serializable /* -1 */;
    FcList* buildActionKeys; FcList* buildActionValues;   /* NULL: none (a Dictionary<string, string> in the order of the file) */
    const char* tag;               /* `tag`: what the project is for, free text (NULL: none); publish knows two (pjPublishRank) */
    PjAutomation* automation;      /* NULL: no such block */
    PjPublish* publish; FcList* includedDirectories; FcList* excludedDirectories; int syncGitignore /* -1 */;
    const FjValue* generators; const FjValue* spark;   /* (`generators` and `spark` as they were read: project/generators.c; NULL: none) */
    FcList* fileTypes;             /* PjFileType* (`fileTypes`; NULL: none) */
    int desktopEntry;              /* `desktopEntry`: 0 off (false), 1 on, -1 not set (on) - build/desktop.c */
    FcList* desktopCategories;     /* `desktopEntry.categories` (NULL: the default, Utility) */
    const char* filePath; const char* directory;
} PjProject;

typedef struct PjSolution { int format; const char* name; FcList* projects; FcList* folders; const char* startup; PjSettings* settings; const char* notes; const char* filePath; const char* directory;
    FcList* buildActionKeys; FcList* buildActionValues;   /* those of the files beside its projects (as in PjProject; NULL: none) */
    PjAutomation* automation;
} PjSolution;

#define PJ_EXE 0
#define PJ_LIBRARY 1

/* the errors of the projects and of the packages: their message */
_Noreturn static void pjThrow(FcCtx* c, const char* message) { fcThrow(c, FC_ERR_PROJECT, 0, 0, NULL, message); }
_Noreturn static void pkThrow(FcCtx* c, const char* message) { fcThrow(c, FC_ERR_PACKAGE, 0, 0, NULL, message); }

/* ---- texts and paths ---- */
static int pjCmpIgnoreCase(const char* a, const char* b) {   /* ignoring case (ASCII; the rest by its units) */
    for (;; a++, b++) {
        int x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y || !x) return x - y;
    }
}
static bool pjIEq(const char* a, const char* b) { return a && b && pjCmpIgnoreCase(a, b) == 0; }
/* OrderBy(OrdinalIgnoreCase).ThenBy(Ordinal) */
static int pjCmpPathOrder(const void* a, const void* b) {
    const char* x = *(const char* const*)a;
    const char* y = *(const char* const*)b;
    int r = pjCmpIgnoreCase(x, y);
    return r ? r : strcmp(x, y);
}
static int pjCmpIgnoreCaseQ(const void* a, const void* b) { return pjCmpIgnoreCase(*(const char* const*)a, *(const char* const*)b); }
/* a stable sort (the LINQ OrderBy): insertion over the list */
static void pjStableSort(FcList* l, int (*cmp)(const void*, const void*)) {
    int i, k;
    for (i = 1; i < l->count; i++) {
        void* x = l->items[i];
        for (k = i; k > 0 && cmp(&l->items[k - 1], &x) > 0; k--) l->items[k] = l->items[k - 1];
        l->items[k] = x;
    }
}
static const char* pjLower(FcCtx* c, const char* s) { return fcAsciiLower(c, s); }
static const char* pjReplaceChar(FcCtx* c, const char* s, char from, char to) {
    char* r = (char*)fcStr(c, s);
    char* p;
    for (p = r; *p; p++) if (*p == from) *p = to;
    return r;
}
static bool pjIsWhite(const char* s) {   /* string.IsNullOrWhiteSpace */
    const unsigned char* p = (const unsigned char*)s;
    if (!s) return true;
    while (*p) if (!fcIsWhiteSpace(fc8Next(&p))) return false;
    return true;
}
static const char* pjTrim(FcCtx* c, const char* s) { return fgTrim(c, s); }
/* string.TrimEnd(): the white space at the end */
static const char* pjTrimEndWs(FcCtx* c, const char* s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == '\v' || s[n - 1] == '\f')) n--;
    return fcStrN(c, s, n);
}
/* Path.GetFullPath(path, basePath) */
static const char* pjFull(FcCtx* c, const char* path, const char* basePath) { return fcFullPath(c, basePath ? basePath : ".", path); }
/* Path.GetFileName / GetFileNameWithoutExtension / GetExtension */
static const char* pjFileName(const char* p) { return fcBaseName(p); }
static const char* pjExtension(FcCtx* c, const char* p) {
    const char* name = fcBaseName(p);
    const char* dot = strrchr(name, '.');
    return dot ? fcStr(c, dot) : "";
}
static const char* pjStem(FcCtx* c, const char* p) {
    const char* name = fcBaseName(p);
    const char* dot = strrchr(name, '.');
    return dot ? fcStrN(c, name, (size_t)(dot - name)) : fcStr(c, name);
}
static const char* pjCombine(FcCtx* c, const char* a, const char* b) { return b[0] == '/' ? fcStr(c, b) : nbCombine(c, a, b); }
/* Path.GetRelativePath(directory, path) of full paths, with `/` (pjRelative) */
static const char* pjRelative(FcCtx* c, const char* directory, const char* path) {
    FcList* a = fgSplit(c, directory, '/');
    FcList* b = fgSplit(c, path, '/');
    FcBuf o = {0};
    int i = 0, k, n = 0;
    FcList* x = fcListNew(c);
    FcList* y = fcListNew(c);
    for (k = 0; k < a->count; k++) if (*(const char*)a->items[k]) fcListAdd(c, x, a->items[k]);
    for (k = 0; k < b->count; k++) if (*(const char*)b->items[k]) fcListAdd(c, y, b->items[k]);
    while (i < x->count && i < y->count && streq0((const char*)x->items[i], (const char*)y->items[i])) i++;
    fcBufStr(&o, "");
    for (k = i; k < x->count; k++) { if (n++) fcBufChar(&o, '/'); fcBufStr(&o, ".."); }
    for (k = i; k < y->count; k++) { if (n++) fcBufChar(&o, '/'); fcBufStr(&o, (const char*)y->items[k]); }
    if (n == 0) fcBufStr(&o, ".");
    return fcBufDone(c, &o);
}
static bool pjListHasIgnoreCase(const FcList* l, const char* s) {
    int i;
    if (l) for (i = 0; i < l->count; i++) if (pjIEq((const char*)l->items[i], s)) return true;
    return false;
}

/* ---- reading the JSON of a project or a solution (`what`; the names of the members in any case) ---- */
typedef struct PjJson { FcCtx* c; const char* what; const char* file; } PjJson;
/* the property of an object by name in any case (the last one wins) */
static FjValue* pjProp(const FjValue* o, const char* name) {
    int i;
    if (!o || o->kind != FJK_OBJECT) return NULL;
    for (i = o->names->count - 1; i >= 0; i--) if (pjIEq((const char*)o->names->items[i], name)) return (FjValue*)o->items->items[i];
    return NULL;
}
/* "The project file '/x/a.fireproj' is not valid: ..." */
_Noreturn static void pjInvalid(PjJson* j, const char* message) { pjThrow(j->c, fcFmt(j->c, "The %s file '%s' is not valid: %s", j->what, j->file, message)); }
_Noreturn static void pjBadValue(PjJson* j, const FjValue* v, const char* expected, const char* path) { pjInvalid(j, fjExpected(j->c, v, expected, path)); }
static const char* pjStr(PjJson* j, const FjValue* o, const char* name, const char* path) {
    FjValue* v = pjProp(o, name);
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != FJK_STRING) pjBadValue(j, v, "a string", fcFmt(j->c, "%s.%s", path, name));
    return v->text;
}
static int pjInt(PjJson* j, const FjValue* o, const char* name, const char* path, int otherwise) {
    FjValue* v = pjProp(o, name);
    int x;
    if (!v || v->kind == FJK_NULL) return otherwise;
    if (!fjTryGetInt32(v, &x)) pjBadValue(j, v, "a whole number", fcFmt(j->c, "%s.%s", path, name));
    return x;
}
/* `"arrayWidth"`: "native", 32 or 64 (a number or its text) */
static int pjArrayWidth(PjJson* j, const FjValue* o) {
    FjValue* v = pjProp(o, "arrayWidth");
    int x;
    if (!v || v->kind == FJK_NULL) return 0;
    if (v->kind == FJK_STRING) return fcArrayWidthParse(v->text);
    return fjTryGetInt32(v, &x) ? fcArrayWidthParse(fcFmt(j->c, "%d", x)) : FC_ARRAY_BAD;
}
static int pjBool(PjJson* j, const FjValue* o, const char* name, const char* path, int otherwise) {   /* -1: null / not there */
    FjValue* v = pjProp(o, name);
    if (!v || v->kind == FJK_NULL) return otherwise;
    if (v->kind != FJK_TRUE && v->kind != FJK_FALSE) pjBadValue(j, v, "true or false", fcFmt(j->c, "%s.%s", path, name));
    return v->kind == FJK_TRUE;
}
static FcList* pjStrList(PjJson* j, const FjValue* o, const char* name, const char* path) {   /* NULL: null / not there */
    FjValue* v = pjProp(o, name);
    FcList* l;
    int i;
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != FJK_ARRAY) pjBadValue(j, v, "a list of strings", fcFmt(j->c, "%s.%s", path, name));
    l = fcListNew(j->c);
    for (i = 0; i < v->items->count; i++) {
        FjValue* e = (FjValue*)v->items->items[i];
        if (e->kind == FJK_NULL) { fcListAdd(j->c, l, NULL); continue; }
        if (e->kind != FJK_STRING) pjBadValue(j, e, "a string", fcFmt(j->c, "%s.%s[%d]", path, name, i));
        fcListAdd(j->c, l, (void*)e->text);
    }
    return l;
}
/* NativeSourceListConverter.Read */
static FgSrcList* pjSrcList(PjJson* j, const FjValue* v, const char* path) {
    FgSrcList* l;
    int i;
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != FJK_ARRAY) pjBadValue(j, v, "a list of native sources ([\"native/x.h\", { \"file\": \"native/y.h\", \"order\": 10 }])", path);
    l = (FgSrcList*)fcAlloc(j->c, sizeof *l);
    l->files = fcListNew(j->c);
    l->orders = fcListNew(j->c);
    for (i = 0; i < v->items->count; i++) {
        FjValue* e = (FjValue*)v->items->items[i];
        if (e->kind == FJK_STRING) { fcListAdd(j->c, l->files, (void*)e->text); fcListAdd(j->c, l->orders, FC_IVAL(INT_MIN)); }
        else if (e->kind == FJK_OBJECT) {
            const char* file = NULL;
            int order = INT_MIN, k;
            for (k = 0; k < e->names->count; k++) {
                const char* name = (const char*)e->names->items[k];
                FjValue* x = (FjValue*)e->items->items[k];
                if (pjIEq(name, "file")) {
                    if (x->kind != FJK_STRING) pjBadValue(j, x, "a path", fcFmt(j->c, "%s[%d].file", path, i));
                    file = x->text;
                } else if (pjIEq(name, "order")) {
                    if (!fjTryGetInt32(x, &order)) pjBadValue(j, x, "a whole number", fcFmt(j->c, "%s[%d].order", path, i));
                } else pjInvalid(j, fcFmt(j->c, "'%s[%d]' has 'file' and 'order', not '%s'.", *path == '$' ? path + 2 : path, i, name));
            }
            if (pjIsWhite(file)) pjInvalid(j, fcFmt(j->c, "'%s[%d]' needs 'file'.", *path == '$' ? path + 2 : path, i));
            /* (SetOrder of an entry that is there twice: the last order counts - fgSrcOrderOf takes the last) */
            fcListAdd(j->c, l->files, (void*)file);
            fcListAdd(j->c, l->orders, FC_IVAL(order));
        } else pjBadValue(j, e, "\"path\" or { \"file\": \"path\", \"order\": n }", fcFmt(j->c, "%s[%d]", path, i));
    }
    return l;
}
static FcList* pjKeyed(PjJson* j, const FjValue* v, bool sourceLists, const char* path) {
    FcList* l;
    int i;
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != FJK_OBJECT) pjBadValue(j, v, sourceLists ? "an object with a list of sources for each platform" : "an object with a list of strings for each platform", path);
    l = fcListNew(j->c);
    for (i = 0; i < v->names->count; i++) {
        const char* key = (const char*)v->names->items[i];
        FjValue* x = (FjValue*)v->items->items[i];
        FgKeyed* k = NULL;
        int n;
        for (n = 0; n < l->count; n++) if (streq0(((FgKeyed*)l->items[n])->key, key)) k = (FgKeyed*)l->items[n];
        if (!k) { k = (FgKeyed*)fcAlloc(j->c, sizeof *k); k->key = key; fcListAdd(j->c, l, k); }
        if (sourceLists) k->value = pjSrcList(j, x, fcFmt(j->c, "%s.%s", path, key));
        else {
            FjValue wrap;
            FcList* names = fcListNew(j->c);
            FcList* items = fcListNew(j->c);
            memset(&wrap, 0, sizeof wrap);
            wrap.kind = FJK_OBJECT; wrap.names = names; wrap.items = items;
            fcListAdd(j->c, names, (void*)key); fcListAdd(j->c, items, x);
            k->value = pjStrList(j, &wrap, key, path);
        }
    }
    return l;
}
/* a list of native functions (names in any case) */
static FcList* pjFunctions(PjJson* j, const FjValue* v, const char* path) {
    FcList* l;
    int i;
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != FJK_ARRAY) pjBadValue(j, v, "a list of native functions", path);
    l = fcListNew(j->c);
    for (i = 0; i < v->items->count; i++) {
        FjValue* e = (FjValue*)v->items->items[i];
        FgPkgFn* fn = (FgPkgFn*)fcAlloc(j->c, sizeof *fn);
        const char* p = fcFmt(j->c, "%s[%d]", path, i);
        if (e->kind != FJK_OBJECT) pjBadValue(j, e, "an object that describes a native function", p);
        fn->name = pjStr(j, e, "name", p); if (!fn->name) fn->name = "";
        fn->arguments = pjInt(j, e, "arguments", p, 0);
        fn->cpp = pjStr(j, e, "cpp", p); if (!fn->cpp) fn->cpp = "";
        fn->cfn = pjStr(j, e, "c", p);
        fn->needsList = pjBool(j, e, "needsList", p, 0) == 1;
        fn->returnsReference = pjBool(j, e, "returnsReference", p, 0) == 1;
        fn->host = pjBool(j, e, "host", p, 0) == 1;
        fn->returns = pjStr(j, e, "returns", p);
        fn->parameters = pjStrList(j, e, "parameters", p);
        fn->capability = pjStr(j, e, "capability", p);
        fcListAdd(j->c, l, fn);
    }
    return l;
}
static FcList* pjUses(PjJson* j, const FjValue* v, const char* path) {
    FcList* l;
    int i;
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != FJK_ARRAY) pjBadValue(j, v, "a list of imports", path);
    l = fcListNew(j->c);
    for (i = 0; i < v->items->count; i++) {
        FjValue* e = (FjValue*)v->items->items[i];
        FgNativeUse* u = (FgNativeUse*)fcAlloc(j->c, sizeof *u);
        if (e->kind == FJK_STRING) { u->import = e->text; u->platforms = fcListNew(j->c); }
        else if (e->kind == FJK_OBJECT) {
            int k;
            u->import = "";
            u->platforms = fcListNew(j->c);
            for (k = 0; k < e->names->count; k++) {
                const char* name = (const char*)e->names->items[k];
                FjValue* x = (FjValue*)e->items->items[k];
                if (pjIEq(name, "import") && x->kind == FJK_STRING) u->import = x->text;
                else if (pjIEq(name, "platforms") && x->kind == FJK_ARRAY) {
                    int m;
                    for (m = 0; m < x->items->count; m++) if (((FjValue*)x->items->items[m])->kind == FJK_STRING) fcListAdd(j->c, u->platforms, (void*)((FjValue*)x->items->items[m])->text);
                } else if (pjIEq(name, "import")) pjBadValue(j, x, "the name of an import", fcFmt(j->c, "%s[%d].import", path, i));
                else if (pjIEq(name, "platforms")) pjBadValue(j, x, "a list of strings", fcFmt(j->c, "%s[%d].platforms", path, i));
                else pjInvalid(j, fcFmt(j->c, "'%s[%d]' has 'import' and 'platforms', not '%s'.", *path == '$' ? path + 2 : path, i, name));
            }
        } else pjBadValue(j, e, "\"import\" or { \"import\": \"name\", \"platforms\": [ \"posix\", ... ] }", fcFmt(j->c, "%s[%d]", path, i));
        fcListAdd(j->c, l, u);
    }
    return l;
}
static PjSettings* pjSettingsNew(FcCtx* c) {
    PjSettings* s = (PjSettings*)fcAlloc(c, sizeof *s);
    s->floatWidth = s->intWidth = s->baud = FC_NULL_INT;
    return s;
}
static PjSettings* pjReadSettings(PjJson* j, const FjValue* v, const char* path) {
    PjSettings* s = pjSettingsNew(j->c);
    FjValue* x;
    if (!v || v->kind == FJK_NULL) return s;
    if (v->kind != FJK_OBJECT) pjBadValue(j, v, "an object with the settings", path);
    s->subsystem = pjStr(j, v, "subsystem", path);
    s->mode = pjStr(j, v, "mode", path);
    s->floatWidth = pjInt(j, v, "floatWidth", path, FC_NULL_INT);
    s->intWidth = pjInt(j, v, "intWidth", path, FC_NULL_INT);
    s->arrayWidth = pjArrayWidth(j, v);
    s->name = pjStr(j, v, "name", path);
    s->codename = pjStr(j, v, "codename", path);
    s->description = pjStr(j, v, "description", path);
    s->author = pjStr(j, v, "author", path);
    s->license = pjStr(j, v, "license", path);
    s->comments = pjStr(j, v, "comments", path);
    s->icon = pjStr(j, v, "icon", path);
    s->version = pjStr(j, v, "version", path);
    s->fileVersion = pjStr(j, v, "fileVersion", path);
    s->defines = pjStrList(j, v, "defines", path);
    s->noWarn = pjStrList(j, v, "noWarn", path);
    s->engine = pjStr(j, v, "engine", path);
    s->target = pjStr(j, v, "target", path);
    s->toolchain = pjStr(j, v, "toolchain", path);
    s->linkage = pjStr(j, v, "linkage", path);
    /* StrippingTextConverter: a number as its text, a string as it is */
    if ((x = pjProp(v, "stripping")) != NULL && x->kind != FJK_NULL) {
        if (x->kind == FJK_STRING) s->stripping = x->text;
        else if (x->kind == FJK_NUMBER) s->stripping = x->text;   /* (the text of the number as it stands) */
        else pjBadValue(j, x, "a number (0-3) or a name (none, protected, methods, all)", fcFmt(j->c, "%s.stripping", path));
    }
    s->optimize = pjStr(j, v, "optimize", path);
    s->output = pjStr(j, v, "output", path);
    s->typeChecking = pjStr(j, v, "typeChecking", path);
    s->globalJobs = pjStr(j, v, "globalJobs", path);
    s->stackTrace = pjStr(j, v, "stackTrace", path);
    s->stackGuard = pjStr(j, v, "stackGuard", path);
    /* (a number of bytes as its text, "4 KB" as it is) */
    if ((x = pjProp(v, "memoryReserve")) != NULL && x->kind != FJK_NULL) {
        if (x->kind == FJK_STRING || x->kind == FJK_NUMBER) s->memoryReserve = x->text;
        else pjThrow(j->c, fcFmt(j->c, "The %s file is not valid: settings.memoryReserve: a size (a number of bytes, or a text like \"4 KB\"), 0 for none, or \"auto\".", j->what));
    }
    s->arguments = pjStrList(j, v, "arguments", path);
    s->port = pjStr(j, v, "port", path);
    s->baud = pjInt(j, v, "baud", path, FC_NULL_INT);
    s->windowClass = pjStr(j, v, "windowClass", path);
    s->markupBinding = pjStr(j, v, "markupBinding", path);
    s->versionAutoIncrement = pjStr(j, v, "versionAutoIncrement", path);
    s->defaultNamespace = pjStr(j, v, "defaultNamespace", path);
    return s;
}

/* the settings of two levels as one: what `high` does not set is `low`'s */
#define PJ_PICK(f) r->f = high && high->f ? high->f : low ? low->f : NULL
#define PJ_PICKI(f) r->f = high && high->f != FC_NULL_INT ? high->f : low ? low->f : FC_NULL_INT
static PjSettings* pjSettingsMerge(FcCtx* c, const PjSettings* high, const PjSettings* low) {
    PjSettings* r = pjSettingsNew(c);
    FcList* defines = fcListNew(c);
    FcList* noWarn = fcListNew(c);
    int k, i;
    PJ_PICK(subsystem); PJ_PICK(mode); PJ_PICKI(floatWidth); PJ_PICKI(intWidth); r->arrayWidth = high && high->arrayWidth ? high->arrayWidth : low ? low->arrayWidth : 0; PJ_PICK(name); PJ_PICK(codename); PJ_PICK(description); PJ_PICK(author);
    PJ_PICK(license); PJ_PICK(comments); PJ_PICK(icon); PJ_PICK(version); PJ_PICK(fileVersion); PJ_PICK(engine); PJ_PICK(target); PJ_PICK(toolchain);
    PJ_PICK(linkage); PJ_PICK(stripping); PJ_PICK(optimize); PJ_PICK(output); PJ_PICK(typeChecking); PJ_PICK(globalJobs); PJ_PICK(stackTrace); PJ_PICK(stackGuard); PJ_PICK(memoryReserve); PJ_PICK(arguments); PJ_PICK(port); PJ_PICKI(baud);
    PJ_PICK(windowClass); PJ_PICK(markupBinding); PJ_PICK(versionAutoIncrement); PJ_PICK(defaultNamespace);
    for (k = 0; k < 2; k++) {
        const PjSettings* s = k == 0 ? high : low;
        if (s && s->defines) for (i = 0; i < s->defines->count; i++) if (!fcListHasStr(defines, (const char*)s->defines->items[i])) fcListAdd(c, defines, s->defines->items[i]);
        if (s && s->noWarn) for (i = 0; i < s->noWarn->count; i++) if (s->noWarn->items[i] && !fcListHasStr(noWarn, (const char*)s->noWarn->items[i])) fcListAdd(c, noWarn, s->noWarn->items[i]);
    }
    r->defines = defines->count > 0 ? defines : NULL;
    r->noWarn = noWarn->count > 0 ? noWarn : NULL;
    return r;
}
#undef PJ_PICK
#undef PJ_PICKI
/* WithAbsolutePaths: `icon` and `output` relative to the folder of the file that holds them */
static PjSettings* pjSettingsAbsolute(FcCtx* c, const PjSettings* s, const char* directory) {
    PjSettings* r = pjSettingsMerge(c, s, NULL);
    if (r->icon && *r->icon) r->icon = pjFull(c, r->icon, directory);
    if (r->output && *r->output) r->output = pjFull(c, r->output, directory);
    return r;
}
static const char* const pjSubsystems[] = { "console", "gui" };
static const char* const pjModes[] = { "debug", "release", "performance" };
static const char* const pjEngines[] = { "vm", "native" };
static const char* const pjGlobalJobsModes[] = { "safepoints", "sleep", "sync" };
static const char* const pjStackTraceModes[] = { "off", "calls", "lines" };
static const char* const pjStackGuardModes[] = { "auto", "on", "off" };
static const char* const pjOptimizations[] = { "speed", "size" };
static const char* const pjStrippings[] = { "none", "protected", "methods", "all" };
static bool pjIn(const char* const* names, int n, const char* s) { int i; for (i = 0; i < n; i++) if (streq0(names[i], s)) return true; return false; }
static const char* pjNames(FcCtx* c, const char* const* names, int n) { FcList* l = fcListNew(c); int i; for (i = 0; i < n; i++) fcListAdd(c, l, (void*)names[i]); return fgJoin(c, l, ", "); }
/* ---- the default namespace of new code files (settings.defaultNamespace; docs/tools/projects.md "The default namespace") ----
 * The ONE place that says which namespace a new file gets: `forge new` (templates.c) and `forge plan --json` ("defaultNamespace" of a project, which spark
 * takes) call pjDefaultNamespace. Set: the setting as written (trimmed). Not set: the name of the project made into a namespace name - the dots stay
 * (nested namespaces: `Shop.Core`), every other character that is no letter, digit or '_' becomes '_', a part that starts with a digit or is a keyword
 * gets a '_' in front, empty parts (`a..b`, a leading or trailing dot) go; nothing left: no namespace (""). */
static bool pjIsNamespaceName(const char* s) {
    const unsigned char* p = (const unsigned char*)s;
    if (!p) return false;
    for (;;) {
        const unsigned char* start = p;
        char word[64];
        size_t n;
        if (!(isalpha(*p) || *p == '_' || *p >= 0x80)) return false;
        while (*p && (isalnum(*p) || *p == '_' || *p >= 0x80)) p++;
        n = (size_t)(p - start);
        if (n < sizeof word) { memcpy(word, start, n); word[n] = 0; if (fcIsKeyword(word)) return false; }
        if (!*p) return true;
        if (*p != '.') return false;
        p++;
    }
}
static const char* pjNamespaceOfName(FcCtx* c, const char* name) {
    FcList* parts = fgSplit(c, name ? name : "", '.');
    FcList* out = fcListNew(c);
    int i;
    for (i = 0; i < parts->count; i++) {
        const unsigned char* p = (const unsigned char*)parts->items[i];
        FcBuf b = {0};
        const char* s;
        if (!*p) continue;
        fcBufStr(&b, "");
        while (*p) {
            if (*p >= 0x80) { fcBufChar(&b, (char)*p++); continue; }   /* (a letter of another script stays; the bytes of its UTF-8 form are copied) */
            fcBufChar(&b, isalnum(*p) || *p == '_' ? (char)*p : '_');
            p++;
        }
        s = fcBufDone(c, &b);
        fcListAdd(c, out, (void*)((isdigit((unsigned char)s[0]) || fcIsKeyword(s)) ? fcFmt(c, "_%s", s) : s));
    }
    return fgJoin(c, out, ".");
}
static const char* pjDefaultNamespace(FcCtx* c, const PjSettings* settings, const char* projectName) {
    if (settings && settings->defaultNamespace && !pjIsWhite(settings->defaultNamespace)) return pjTrim(c, settings->defaultNamespace);
    return pjNamespaceOfName(c, projectName);
}

/* the problems of the settings */
static void pjSettingsValidate(FcCtx* c, const PjSettings* s, FcList* problems) {
    int i;
    if (s->subsystem && !pjIn(pjSubsystems, 2, s->subsystem)) fcListAdd(c, problems, (void*)fcFmt(c, "settings.subsystem '%s' is not one of: %s.", s->subsystem, pjNames(c, pjSubsystems, 2)));
    if (s->mode && !pjIn(pjModes, 3, s->mode)) fcListAdd(c, problems, (void*)fcFmt(c, "settings.mode '%s' is not one of: %s.", s->mode, pjNames(c, pjModes, 3)));
    if (s->floatWidth != FC_NULL_INT && s->floatWidth != 32 && s->floatWidth != 64) fcListAdd(c, problems, (void*)"settings.floatWidth must be 32 or 64.");
    if (s->intWidth != FC_NULL_INT && s->intWidth != 16 && s->intWidth != 32 && s->intWidth != 64) fcListAdd(c, problems, (void*)"settings.intWidth must be 16, 32 or 64.");
    if (s->arrayWidth == FC_ARRAY_BAD) fcListAdd(c, problems, (void*)"settings.arrayWidth must be native, 32 or 64.");
    if (s->typeChecking && !streq0(s->typeChecking, "lax") && !streq0(s->typeChecking, "strict")) fcListAdd(c, problems, (void*)"settings.typeChecking must be lax or strict.");
    if (s->markupBinding && !streq0(s->markupBinding, "lax") && !streq0(s->markupBinding, "strict")) fcListAdd(c, problems, (void*)"settings.markupBinding must be lax or strict.");
    if (s->globalJobs && !pjIn(pjGlobalJobsModes, 3, pjLower(c, s->globalJobs))) fcListAdd(c, problems, (void*)fcFmt(c, "settings.globalJobs '%s' is not one of: %s.", s->globalJobs, pjNames(c, pjGlobalJobsModes, 3)));
    if (s->stackTrace && !pjIn(pjStackTraceModes, 3, pjLower(c, s->stackTrace))) fcListAdd(c, problems, (void*)fcFmt(c, "settings.stackTrace '%s' is not one of: %s.", s->stackTrace, pjNames(c, pjStackTraceModes, 3)));
    if (s->stackGuard && !pjIn(pjStackGuardModes, 3, pjLower(c, s->stackGuard))) fcListAdd(c, problems, (void*)fcFmt(c, "settings.stackGuard '%s' is not one of: %s.", s->stackGuard, pjNames(c, pjStackGuardModes, 3)));
    if (s->memoryReserve && fcMemoryReserveParse(s->memoryReserve) == FC_RESERVE_BAD) fcListAdd(c, problems, (void*)fcFmt(c, "settings.memoryReserve '%s' is not a size (bytes, or a text like \"4 KB\"; 0: none) or auto.", s->memoryReserve));
    if (s->engine && !pjIn(pjEngines, 2, s->engine)) fcListAdd(c, problems, (void*)fcFmt(c, "settings.engine '%s' is not one of: %s.", s->engine, pjNames(c, pjEngines, 2)));
    if (s->stripping && !(strlen(s->stripping) == 1 && s->stripping[0] >= '0' && s->stripping[0] <= '3') && !pjIn(pjStrippings, 4, pjLower(c, s->stripping)))
        fcListAdd(c, problems, (void*)fcFmt(c, "settings.stripping '%s' is not one of: 0, 1, 2, 3, %s.", s->stripping, pjNames(c, pjStrippings, 4)));
    if (s->optimize && !pjIn(pjOptimizations, 2, pjLower(c, s->optimize))) fcListAdd(c, problems, (void*)fcFmt(c, "settings.optimize '%s' is not one of: %s.", s->optimize, pjNames(c, pjOptimizations, 2)));
    if (s->windowClass && !streq0(pjLower(c, s->windowClass), "shared") && !streq0(pjLower(c, s->windowClass), "instance"))
        fcListAdd(c, problems, (void*)fcFmt(c, "settings.windowClass '%s' is not one of: shared, instance.", s->windowClass));
    if (s->versionAutoIncrement && !streq0(pjLower(c, s->versionAutoIncrement), "build") && !streq0(pjLower(c, s->versionAutoIncrement), "patch"))
        fcListAdd(c, problems, (void*)fcFmt(c, "settings.versionAutoIncrement '%s' is not one of: build, patch.", s->versionAutoIncrement));
    if (s->defaultNamespace && !pjIsWhite(s->defaultNamespace) && !pjIsNamespaceName(pjTrim(c, s->defaultNamespace)))
        fcListAdd(c, problems, (void*)fcFmt(c, "settings.defaultNamespace '%s' is not a namespace (names of letters, digits and '_' that are not keywords, joined by dots).", s->defaultNamespace));
    if (s->baud != FC_NULL_INT && s->baud <= 0) fcListAdd(c, problems, (void*)"settings.baud must be a positive number (e.g. 115200).");
    if (s->defines)
        for (i = 0; i < s->defines->count; i++) {
            const char* d = (const char*)s->defines->items[i];
            const unsigned char* p = (const unsigned char*)d;
            bool white = pjIsWhite(d);
            while (!white && *p) if (fcIsWhiteSpace(fc8Next(&p))) white = true;
            if (white) fcListAdd(c, problems, (void*)fcFmt(c, "settings.defines: '%s' is not a symbol name.", d ? d : ""));
        }
}

/* ---- the build actions (docs/tools/projects.md "Build actions") ----
 * Every file and folder has one. The project file names only what differs from what the folder and the file type give (project/projectfiles.c pjItemOf). */
enum { PJ_ACT_BUILD, PJ_ACT_ASSET, PJ_ACT_IGNORE, PJ_ACT_AUTOMATION, PJ_ACT_NATIVE };
static const char* const pjActionNames[] = { "build", "asset", "ignore", "automation", "native" };
/* the action a text names (-1: none). The names of before are read as well: copy = asset, copyAlways = asset with `always`, win32Resource = build */
static const char* pjActionWord(FcCtx* c, const char* text) {   /* lower case, without '-' and '_' */
    FcBuf b = {0};
    const char* p;
    fcBufStr(&b, "");
    for (p = pjTrim(c, text ? text : ""); *p; p++) if (*p != '-' && *p != '_') fcBufChar(&b, *p);
    return pjLower(c, fcBufDone(c, &b));
}
static int pjActionParse(FcCtx* c, const char* text, bool* always) {
    const char* s = pjActionWord(c, text);
    if (always) *always = false;
    if (streq0(s, "build") || streq0(s, "compile") || streq0(s, "default") || streq0(s, "win32resource")) return PJ_ACT_BUILD;
    if (streq0(s, "ignore") || streq0(s, "none") || streq0(s, "exclude")) return PJ_ACT_IGNORE;
    if (streq0(s, "asset") || streq0(s, "copy") || streq0(s, "copyifnewer")) return PJ_ACT_ASSET;
    if (streq0(s, "copyalways")) { if (always) *always = true; return PJ_ACT_ASSET; }
    if (streq0(s, "automation")) return PJ_ACT_AUTOMATION;
    if (streq0(s, "native")) return PJ_ACT_NATIVE;
    return -1;
}
static bool pjIsPattern(const char* text) { return strchr(text, '*') || strchr(text, '?'); }
static const char* pjActionNormalize(FcCtx* c, const char* rel) {
    const char* p = pjReplaceChar(c, rel, '\\', '/');
    while (fcStartsWith(p, "./")) p += 2;
    return p;
}
static const char* pjActionMisfit(FcCtx* c, const char* rel, int action);   /* (project/projectfiles.c) */

/* ---- PublishSettings ---- */
static PjPublish* pjReadPublish(PjJson* j, const FjValue* v) {
    PjPublish* p;
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != FJK_OBJECT) pjBadValue(j, v, "an object with the settings of the publishing", "$.publish");
    p = (PjPublish*)fcAlloc(j->c, sizeof *p);
    p->enabled = pjBool(j, v, "enabled", "$.publish", 0) == 1;
    p->enabledGiven = pjBool(j, v, "enabled", "$.publish", -1) >= 0;
    p->targets = pjStrList(j, v, "targets", "$.publish");
    p->engine = pjStr(j, v, "engine", "$.publish");
    p->mode = pjStr(j, v, "mode", "$.publish");
    p->target = pjStr(j, v, "target", "$.publish");
    p->toolchain = pjStr(j, v, "toolchain", "$.publish");
    p->clean = pjBool(j, v, "clean", "$.publish", -1);
    return p;
}
/* the place of a project in the publish of a solution: 0 the first, 1 the tag `uninstaller`, 2 `installer` (a program that packs what the others published) */
static int pjPublishRank(const PjProject* p) {
    if (!p->tag || p->type != PJ_EXE) return 0;
    return pjIEq(p->tag, "uninstaller") ? 1 : pjIEq(p->tag, "installer") ? 2 : 0;
}
/* is publishing on? the two tags switch it on, `"enabled": false` off again */
static bool pjPublishes(const PjProject* p) {
    if (p->publish && p->publish->enabledGiven) return p->publish->enabled;
    return pjPublishRank(p) > 0;
}
static void pjPublishValidate(FcCtx* c, const PjPublish* p, FcList* problems) {
    int i;
    if (p->engine && !pjIn(pjEngines, 2, p->engine)) fcListAdd(c, problems, (void*)fcFmt(c, "publish.engine '%s' is not one of: %s.", p->engine, pjNames(c, pjEngines, 2)));
    if (p->mode && !pjIn(pjModes, 3, p->mode)) fcListAdd(c, problems, (void*)fcFmt(c, "publish.mode '%s' is not one of: %s.", p->mode, pjNames(c, pjModes, 3)));
    if (p->targets) for (i = 0; i < p->targets->count; i++) if (pjIsWhite((const char*)p->targets->items[i])) fcListAdd(c, problems, (void*)"publish.targets: an entry is empty.");
}

/* a list of { "project": ... } and { "package": ..., "version": ... } */
static FcList* pjReadReferences(PjJson* j, const FjValue* v, const char* path) {
    FcCtx* c = j->c;
    FcList* l = fcListNew(c);
    int i;
    if (!v || v->kind == FJK_NULL) return l;
    if (v->kind != FJK_ARRAY) pjBadValue(j, v, "a list of references", path);
    for (i = 0; i < v->items->count; i++) {
        FjValue* e = (FjValue*)v->items->items[i];
        PjReference* r = (PjReference*)fcAlloc(c, sizeof *r);
        const char* at = fcFmt(c, "%s[%d]", path, i);
        if (e->kind != FJK_OBJECT) pjBadValue(j, e, "an object with 'project' or 'package'", at);
        r->project = pjStr(j, e, "project", at);
        r->package = pjStr(j, e, "package", at);
        r->version = pjStr(j, e, "version", at);
        fcListAdd(c, l, r);
    }
    return l;
}

/* ---- the scripts (`automation`) ---- */
static const char* const pjNeedKinds[] = { "write", "read", "network", "run", "environment", "secrets", "native" };
#define PJ_NEED_KINDS 7
static const char* pjPrintable(FcCtx* c, const char* s);
static PjAutomation* pjReadAutomation(PjJson* j, const FjValue* v) {
    FcCtx* c = j->c;
    PjAutomation* a;
    const FjValue* needs;
    int i, k;
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != FJK_OBJECT) pjBadValue(j, v, "an object with the scripts of the project", "$.automation");
    a = (PjAutomation*)fcAlloc(c, sizeof *a);
    a->needs = fcListNew(c);
    a->problems = fcListNew(c);
    a->build = pjStr(j, v, "build", "$.automation");
    a->publish = pjStr(j, v, "publish", "$.automation");
    a->references = pjReadReferences(j, pjProp(v, "references"), "$.automation.references");
    needs = pjProp(v, "needs");
    if (!needs || needs->kind == FJK_NULL) return a;
    if (needs->kind != FJK_OBJECT) pjBadValue(j, needs, "an object with what the scripts need", "$.automation.needs");
    for (i = 0; i < needs->names->count; i++) {
        const char* name = (const char*)needs->names->items[i];
        const FjValue* l = (const FjValue*)needs->items->items[i];
        const char* at = fcFmt(c, "$.automation.needs.%s", name);
        const char* kind = NULL;
        for (k = 0; k < PJ_NEED_KINDS; k++) if (pjIEq(name, pjNeedKinds[k])) kind = pjNeedKinds[k];
        if (!kind) { fcListAdd(c, a->problems, (void*)fcFmt(c, "automation.needs: '%s' is not one of: %s.", pjPrintable(c, name), pjNames(c, pjNeedKinds, PJ_NEED_KINDS))); continue; }
        if (l->kind == FJK_NULL) continue;
        if (l->kind != FJK_ARRAY) pjBadValue(j, l, "a list of names or { \"name\": ..., \"why\": ... }", at);
        for (k = 0; k < l->items->count; k++) {
            const FjValue* e = (const FjValue*)l->items->items[k];
            PjNeed* n = (PjNeed*)fcAlloc(c, sizeof *n);
            n->kind = kind;
            if (e->kind == FJK_STRING) n->value = e->text;
            else if (e->kind == FJK_OBJECT) { n->value = pjStr(j, e, "name", fcFmt(c, "%s[%d]", at, k)); n->why = pjStr(j, e, "why", fcFmt(c, "%s[%d]", at, k)); }
            else pjBadValue(j, e, "a name or { \"name\": ..., \"why\": ... }", fcFmt(c, "%s[%d]", at, k));
            if (!n->value) n->value = "";
            fcListAdd(c, a->needs, n);
        }
    }
    return a;
}
/* A line break, another control character, or one that is not seen and changes how a line reads (the marks of the writing direction, blanks without a width): the frame
 * of a script is a file of lines - a value with one would be two entries, and a question about it would show something else than what is allowed. */
static bool pjHasControl(const char* s) {
    const unsigned char* p = (const unsigned char*)s;
    while (p && *p) { uint16_t u = fc8Next(&p); if (u < 0x20 || (u >= 0x7F && u <= 0x9F) || u == 0x61C || u == 0x200B || u == 0x200E || u == 0x200F || (u >= 0x2028 && u <= 0x202E)
        || (u >= 0x2060 && u <= 0x206F) || u == 0xFEFF || (u >= 0xFFF9 && u <= 0xFFFB) || u == 0xDB40 /* (letters of a tag) */) return true; }
    return false;
}
static const char* pjPrintable(FcCtx* c, const char* s) {   /* (such characters as '?': for a message) */
    FcBuf b = {0};
    const unsigned char* p = (const unsigned char*)s;
    fcBufStr(&b, "");
    while (*p) { const unsigned char* at = p; char one[8]; size_t n; fc8Next(&p); n = (size_t)(p - at); memcpy(one, at, n); one[n] = 0; fcBufStr(&b, pjHasControl(one) ? "?" : one); }
    return fcBufDone(c, &b);
}
/* the variable of the environment a secret of a script is in: FIRE_SECRET_<NAME> */
static const char* pjSecretVariable(FcCtx* c, const char* name) {
    char* variable = (char*)fcFmt(c, "FIRE_SECRET_%s", name);
    char* q;
    for (q = variable; *q; q++) *q = isalnum((unsigned char)*q) ? (char)toupper((unsigned char)*q) : '_';
    return variable;
}
static void pjAutomationValidate(FcCtx* c, const PjAutomation* a, FcList* problems) {
    int i, k;
    if (!a) return;
    for (i = 0; i < a->problems->count; i++) fcListAdd(c, problems, a->problems->items[i]);
    for (i = 0; i < 2; i++) {
        const char* s = i ? a->publish : a->build;
        const char* name = i ? "publish" : "build";
        const char* n;
        if (!s || !*s) continue;
        n = pjReplaceChar(c, s, '\\', '/');
        if (pjHasControl(s)) fcListAdd(c, problems, (void*)fcFmt(c, "automation.%s: '%s' has a line break or a control character.", name, pjPrintable(c, s)));
        else if (nbIsRooted(n) || streq0(n, "..") || fcStartsWith(n, "../") || strstr(n, "/../") || fcEndsWith(n, "/..")) fcListAdd(c, problems, (void*)fcFmt(c, "automation.%s: '%s' is not a file below the project.", name, s));
        else if (!pjIEq(pjExtension(c, n), ".fire") && !pjIEq(pjExtension(c, n), ".script")) fcListAdd(c, problems, (void*)fcFmt(c, "automation.%s: '%s' is no script (.fire).", name, s));
    }
    for (i = 0; i < a->references->count; i++) {
        const PjReference* r = (const PjReference*)a->references->items[i];
        if (pjRefIsProject(r) == (r->package && *r->package)) fcListAdd(c, problems, (void*)"automation.references: a reference names either a 'project' or a 'package'.");
    }
    for (i = 0; i < a->needs->count; i++) {
        const PjNeed* n = (const PjNeed*)a->needs->items[i];
        const char* colon = strrchr(n->value, ':');
        const char* p;
        if (pjHasControl(n->value) || (n->why && pjHasControl(n->why))) { fcListAdd(c, problems, (void*)fcFmt(c, "automation.needs.%s: '%s' has a line break or a control character.", n->kind, pjPrintable(c, n->value))); continue; }
        if (pjIsWhite(n->value)) { fcListAdd(c, problems, (void*)fcFmt(c, "automation.needs.%s: an entry is empty.", n->kind)); continue; }
        if (streq0(n->kind, "network")) {
            for (p = colon ? colon + 1 : ""; isdigit((unsigned char)*p); p++) { }
            if (!colon || colon == n->value || !colon[1] || *p || strpbrk(n->value, " \t/")) fcListAdd(c, problems, (void*)fcFmt(c, "automation.needs.network: '%s' is not host:port (\"api.example.com:443\").", n->value));
        } else if (streq0(n->kind, "environment") || streq0(n->kind, "secrets")) {
            for (p = n->value; isalnum((unsigned char)*p) || *p == '_' || *p == '-' || *p == '.' || (*p == '(' || *p == ')'); p++) { }
            if (*p) fcListAdd(c, problems, (void*)fcFmt(c, "automation.needs.%s: '%s' is not a name (letters, digits, '_', '-', '.').", n->kind, n->value));
            for (k = 0; k < i && streq0(n->kind, "secrets"); k++) {
                const PjNeed* m = (const PjNeed*)a->needs->items[k];
                if (streq0(m->kind, "secrets") && !pjIEq(m->value, n->value) && streq0(pjSecretVariable(c, m->value), pjSecretVariable(c, n->value)))
                    fcListAdd(c, problems, (void*)fcFmt(c, "automation.needs.secrets: '%s' and '%s' are the same variable, %s: name one of them differently.", m->value, n->value, pjSecretVariable(c, n->value)));
            }
        }
    }
}

/* `buildActions`: the keys and the actions in the order of the file (NULL: none) */
static void pjReadActions(PjJson* j, const FjValue* v, FcList** keys, FcList** values) {
    FcCtx* c = j->c;
    int i, k;
    if (!v || v->kind == FJK_NULL) return;
    if (v->kind != FJK_OBJECT) pjBadValue(j, v, "an object with an action for each file", "$.buildActions");
    *keys = fcListNew(c);
    *values = fcListNew(c);
    for (i = 0; i < v->names->count; i++) {
        const char* key = (const char*)v->names->items[i];
        const FjValue* x = (const FjValue*)v->items->items[i];
        const char* text = x->kind == FJK_STRING ? x->text : NULL;
        if (x->kind == FJK_OBJECT) {
            /* { "action": "asset", "always": true }: kept as the one word of it (copyAlways) */
            const char* at = fcFmt(c, "$.buildActions.%s", key);
            text = pjStr(j, x, "action", at);
            if (pjBool(j, x, "always", at, 0) == 1 && pjActionParse(c, text, NULL) == PJ_ACT_ASSET) text = "copyAlways";
        } else if (x->kind != FJK_STRING && x->kind != FJK_NULL) pjBadValue(j, x, "the name of an action or { \"action\": \"asset\", \"always\": true }", fcFmt(c, "$.buildActions.%s", key));
        for (k = 0; k < (*keys)->count; k++) if (streq0((const char*)(*keys)->items[k], key)) break;
        if (k < (*keys)->count) (*values)->items[k] = (void*)text;
        else { fcListAdd(c, *keys, (void*)key); fcListAdd(c, *values, (void*)text); }
    }
}
/* the problems of `buildActions` */
static void pjActionsValidate(FcCtx* c, const FcList* keys, const FcList* values, FcList* problems) {
    int i;
    for (i = 0; keys && i < keys->count; i++) {
        const char* key = (const char*)keys->items[i];
        int action = pjActionParse(c, (const char*)values->items[i], NULL);
        const char* wrong = action < 0 || pjIsPattern(key) || fcEndsWith(key, "/") ? NULL : pjActionMisfit(c, key, action);
        if (action < 0)
            fcListAdd(c, problems, (void*)fcFmt(c, "buildActions: '%s' (%s) is not one of: %s.", values->items[i] ? (const char*)values->items[i] : "", key, pjNames(c, pjActionNames, 5)));
        else if (wrong) fcListAdd(c, problems, (void*)wrong);
    }
}

/* ---- FireProject ---- */
static const char* const pjDefaultFiles[] = { "**/*.{fire,script,fi,fic,fxml,biscuit,fdata}" };
static const char* const pjDefaultExclude[] = { "**/code", "**/*.exe", "**/*.dll" };
static const char* const pjSourceExtensions[] = { ".fire", ".script", ".fi", ".fic", ".fxml", ".biscuit", ".fdata" };
static bool pjIsSourceFile(FcCtx* c, const char* path) {
    const char* ext = pjExtension(c, path);
    size_t i;
    for (i = 0; i < sizeof pjSourceExtensions / sizeof pjSourceExtensions[0]; i++) if (pjIEq(ext, pjSourceExtensions[i])) return true;
    return gxIsGeneratedFile(path);   /* (a file a generator of a package makes source of: tools/generate.c) */
}
/* fmIsGenerated: .fxml, .biscuit, .fdata */
static bool pjIsMarkupFile(const char* path) { return fmIsUiMarkup(path) || fmIsBiscuit(path) || fmIsDataModel(path) || gxIsGeneratedFile(path); }   /* (and those of the generators of packages) */

/* a .fireproj read */
static PjProject* pjProjectParse(FcCtx* c, const char* text, const char* full) {
    PjJson j = { c, "project", full };
    FjError error;
    FjValue* root = fjParse(c, text, &error, NULL);
    PjProject* p;
    FjValue* v;
    int i;
    if (!root) pjInvalid(&j, fjErrorText(c, &error));
    if (root->kind == FJK_NULL) pjThrow(c, fcFmt(c, "The project file '%s' is empty.", full));
    if (root->kind != FJK_OBJECT) pjBadValue(&j, root, "an object that describes a project", "$");
    p = (PjProject*)fcAlloc(c, sizeof *p);
    p->format = pjInt(&j, root, "format", "$", 1);
    p->name = pjStr(&j, root, "name", "$");
    if (!p->name) p->name = "";
    p->type = PJ_EXE;
    if ((v = pjProp(root, "type")) != NULL && v->kind != FJK_NULL) {
        int n;
        /* JsonStringEnumConverter(CamelCase): the names in any case, also the numbers */
        if (v->kind == FJK_STRING && pjIEq(v->text, "exe")) p->type = PJ_EXE;
        else if (v->kind == FJK_STRING && pjIEq(v->text, "library")) p->type = PJ_LIBRARY;
        else if (fjTryGetInt32(v, &n)) p->type = n;
        else pjBadValue(&j, v, "\"exe\" or \"library\"", "$.type");
    }
    p->import = pjStr(&j, root, "import", "$");
    p->files = pjStrList(&j, root, "files", "$");
    if (!p->files) p->files = fcListNew(c);
    p->exclude = pjStrList(&j, root, "exclude", "$");
    if (!p->exclude && !pjProp(root, "exclude")) {
        p->exclude = fcListNew(c);
        for (i = 0; i < 3; i++) fcListAdd(c, p->exclude, (void*)pjDefaultExclude[i]);
    }
    if (!p->exclude) p->exclude = fcListNew(c);
    p->entry = pjStr(&j, root, "entry", "$");
    p->references = pjReadReferences(&j, pjProp(root, "references"), "$.references");
    p->settings = pjReadSettings(&j, pjProp(root, "settings"), "$.settings");
    if ((v = pjProp(root, "native")) != NULL && v->kind != FJK_NULL) {
        PjNative* n = (PjNative*)fcAlloc(c, sizeof *n);
        if (v->kind != FJK_OBJECT) pjBadValue(&j, v, "an object that describes the native part of the project", "$.native");
        n->sources = pjSrcList(&j, pjProp(v, "sources"), "$.native.sources");
        n->language = pjStr(&j, v, "language", "$.native");
        n->platformSources = pjKeyed(&j, pjProp(v, "platformSources"), true, "$.native.platformSources");
        n->platforms = pjStrList(&j, v, "platforms", "$.native");
        n->linkLibraries = pjKeyed(&j, pjProp(v, "linkLibraries"), false, "$.native.linkLibraries");
        n->functions = pjFunctions(&j, pjProp(v, "functions"), "$.native.functions");
        n->bridge = pjFunctions(&j, pjProp(v, "bridge"), "$.native.bridge");
        n->exceptions = pjStrList(&j, v, "exceptions", "$.native");
        n->threadSafe = pjBool(&j, v, "threadSafe", "$.native", -1);
        n->reset = pjStr(&j, v, "reset", "$.native");
        n->capability = pjStr(&j, v, "capability", "$.native");
        n->uses = pjUses(&j, pjProp(v, "uses"), "$.native.uses");
        n->headers = pjSrcList(&j, pjProp(v, "headers"), "$.native.headers");
        n->units = pjSrcList(&j, pjProp(v, "units"), "$.native.units");
        n->discover = pjBool(&j, v, "discover", "$.native", -1);
        p->native = n;
    }
    p->standard = pjBool(&j, root, "standard", "$", 0) == 1;
    p->drivers = pjStrList(&j, root, "drivers", "$");
    p->notes = pjStr(&j, root, "notes", "$");
    p->serializable = pjBool(&j, root, "serializable", "$", -1);
    pjReadActions(&j, pjProp(root, "buildActions"), &p->buildActionKeys, &p->buildActionValues);
    p->tag = pjStr(&j, root, "tag", "$");
    if (p->tag) p->tag = pjIsWhite(p->tag) ? NULL : pjTrim(c, p->tag);
    p->automation = pjReadAutomation(&j, pjProp(root, "automation"));
    p->publish = pjReadPublish(&j, pjProp(root, "publish"));
    p->includedDirectories = pjStrList(&j, root, "includedDirectories", "$");
    p->excludedDirectories = pjStrList(&j, root, "excludedDirectories", "$");
    p->syncGitignore = pjBool(&j, root, "syncGitignore", "$", -1);
    if ((v = pjProp(root, "generators")) != NULL && v->kind != FJK_NULL) p->generators = v;
    if ((v = pjProp(root, "spark")) != NULL && v->kind != FJK_NULL) p->spark = v;
    /* desktopEntry: false, true or { "categories": [ ... ] } */
    p->desktopEntry = -1;
    if ((v = pjProp(root, "desktopEntry")) != NULL && v->kind != FJK_NULL) {
        if (v->kind == FJK_OBJECT) { p->desktopEntry = 1; p->desktopCategories = pjStrList(&j, v, "categories", "$.desktopEntry"); }
        else p->desktopEntry = pjBool(&j, root, "desktopEntry", "$", -1);
    }
    if ((v = pjProp(root, "fileTypes")) != NULL && v->kind != FJK_NULL) {
        if (v->kind != FJK_ARRAY) pjBadValue(&j, v, "a list of { \"extension\": \".ext\", \"mimeType\": \"type/name\", ... }", "$.fileTypes");
        p->fileTypes = fcListNew(c);
        for (i = 0; i < v->items->count; i++) {
            FjValue* e = (FjValue*)v->items->items[i];
            PjFileType* t = (PjFileType*)fcAlloc(c, sizeof *t);
            const char* at = fcFmt(c, "$.fileTypes[%d]", i);
            const char* one;
            FcList* more;
            int k;
            if (e->kind != FJK_OBJECT) pjBadValue(&j, e, "{ \"extension\": \".ext\", \"mimeType\": \"type/name\", ... }", at);
            t->extensions = fcListNew(c);
            one = pjStr(&j, e, "extension", at);
            more = pjStrList(&j, e, "extensions", at);
            if (one) fcListAdd(c, t->extensions, (void*)one);
            for (k = 0; more && k < more->count; k++) fcListAdd(c, t->extensions, more->items[k]);
            for (k = 0; k < t->extensions->count; k++) {
                const char* x = (const char*)t->extensions->items[k];
                if (x && *x && x[0] != '.') t->extensions->items[k] = (void*)fcFmt(c, ".%s", x);
            }
            t->mimeType = pjStr(&j, e, "mimeType", at);
            t->name = pjStr(&j, e, "name", at);
            /* icon: a file, or a list of files (the best one per platform: a .png for Linux, an .ico for Windows) */
            {
                FjValue* iv = pjProp(e, "icon");
                FcList* icons = iv && iv->kind == FJK_ARRAY ? pjStrList(&j, e, "icon", at) : NULL;
                const char* single = iv && iv->kind == FJK_ARRAY ? NULL : pjStr(&j, e, "icon", at);
                const char* png = NULL;
                const char* ico = NULL;
                const char* other = NULL;
                if (single) { icons = fcListNew(c); fcListAdd(c, icons, (void*)single); }
                for (k = 0; icons && k < icons->count; k++) {
                    const char* f = (const char*)icons->items[k];
                    if (!f || !*f) continue;
                    f = pjFull(c, f, fcDirectoryName(c, full));
                    if (nbEndsWithI(f, ".png")) { if (!png) png = f; }
                    else if (nbEndsWithI(f, ".ico")) { if (!ico) ico = f; }
                    else if (!other) other = f;   /* (pjProjectValidate says it is no .png or .ico) */
                }
                t->icon = png ? png : ico ? ico : other;
                t->winIcon = ico ? ico : png ? png : other;
            }
            t->id = pjStr(&j, e, "id", at);
            t->progId = pjStr(&j, e, "progId", at);
            t->iconId = pjInt(&j, e, "iconId", at, 0);
            t->group = pjStr(&j, e, "group", at);
            t->subClassOf = pjStr(&j, e, "subClassOf", at);
            t->openWithOnly = pjBool(&j, e, "openWithOnly", at, 0) == 1;
            fcListAdd(c, p->fileTypes, t);
        }
    }
    (void)full;
    return p;
}
/* File.ReadAllText as fc8 (NULL: it cannot be read) */
static const char* pjReadAllText(FcCtx* c, const char* path) {
    FcU16 t = {0};
    const char* r;
    fcSeen(c, path);
    if (!nbFileExists(path) || !fcReadText(path, &t)) return NULL;
    r = fc8FromU16(c, t.p, t.len);
    fcU16Free(&t);
    return r;
}
static PjProject* pjProjectLoad(FcCtx* c, const char* path) {
    const char* full = pjFull(c, path, ".");
    const char* text = pjReadAllText(c, full);
    PjProject* p;
    if (!text) pjThrow(c, fcFmt(c, "Cannot read '%s': the file does not exist or cannot be opened.", full));
    p = pjProjectParse(c, text, full);
    p->filePath = full;
    p->directory = fcDirectoryName(c, full);
    if (pjIsWhite(p->name)) p->name = pjStem(c, full);
    return p;
}
/* DeriveImportName */
static const char* pjDeriveImportName(FcCtx* c, const char* name) {
    FcList* parts = fgSplit(c, name, '.');
    FcList* out = fcListNew(c);
    int i;
    for (i = 0; i < parts->count; i++) {
        const char* part = (const char*)parts->items[i];
        const unsigned char* p = (const unsigned char*)part;
        FcBuf b = {0};
        const char* s;
        if (!*part) continue;
        fcBufStr(&b, "");
        while (*p) {
            uint16_t u = fc8Next(&p);
            fcBufChar(&b, (char)((fcIsLetterOrDigit(u) && u < 128) || u == '_' ? u : '_'));
        }
        s = fcBufDone(c, &b);
        fcListAdd(c, out, (void*)(s[0] == 0 || !isalpha((unsigned char)s[0]) ? fcFmt(c, "L%s", s) : s));
    }
    return out->count == 0 ? "L" : fgJoin(c, out, ".");
}
static const char* pjImportName(FcCtx* c, const PjProject* p) { return !pjIsWhite(p->import) ? p->import : pjDeriveImportName(c, p->name); }

/* an import name: ^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)*$ */
static bool pjIsImportName(const char* s) {
    const char* p = s;
    if (!s) return false;
    for (;;) {
        if (!isalpha((unsigned char)*p) || (unsigned char)*p >= 0x80) return false;
        p++;
        while (*p && (isalnum((unsigned char)*p) || *p == '_')) p++;
        if (!*p) return true;
        if (*p != '.') return false;
        p++;
    }
}
static const char* const pjReservedImportNames[] = {
    "print", "graphics", "windows", "devices", "io", "filesystem", "dialogs", "ui", "linq", "reflection", "time", "random", "testing", "net", "process", "setup", "hash", "compression", "tls",
    "http", "gpio", "i2c", "spi", "wifi", "audio", "usb", "tracker", "scene3d", "scene3d.terrain", "scene3d.effects", "scene3d.physics", "ui.docking", "ui.code", "markdown", "ui.host", "i18n", "json", "circuits",
    "automation", "circuits.ui", "console", "machine", "dos", "xms", "x86", "units.electrical" };
static bool pjIsReservedImport(const char* s) {
    size_t i;
    for (i = 0; i < sizeof pjReservedImportNames / sizeof pjReservedImportNames[0]; i++) if (pjIEq(pjReservedImportNames[i], s)) return true;
    return false;
}
/* the values of a file type with their defaults (PjFileType): the id - the first extension without its dot -, the ProgID - <project name>.<id>, what a
 * ProgID cannot have as '_' -, the ID of its icon group - 101 + its index in `fileTypes` when it has an icon; 0: none */
static const char* pjFileTypeId(FcCtx* c, const PjFileType* t) {
    const char* x;
    (void)c;
    if (t->id && *t->id) return t->id;
    x = t->extensions->count > 0 ? (const char*)t->extensions->items[0] : NULL;
    return x && *x ? (x[0] == '.' ? x + 1 : x) : "file";
}
static const char* pjFileTypeProgId(FcCtx* c, const PjProject* p, const PjFileType* t) {
    char* r;
    char* q;
    if (t->progId && *t->progId) return t->progId;
    r = (char*)fcFmt(c, "%s.%s", p->name && *p->name ? p->name : "fire", pjFileTypeId(c, t));
    for (q = r; *q; q++) if ((unsigned char)*q >= 0x80 || !(isalnum((unsigned char)*q) || *q == '.' || *q == '_' || *q == '-')) *q = '_';
    if (isdigit((unsigned char)r[0])) r = (char*)fcFmt(c, "_%s", r);
    if (strlen(r) > 39) r[39] = 0;
    return r;
}
static int pjFileTypeIconId(const PjFileType* t, int index) {
    if (t->iconId != 0) return t->iconId;
    return t->winIcon && *t->winIcon ? 101 + index : 0;
}
/* The file types as the running program reads them (Setup.FileType.Declared(), docs/tools/projects.md "File types"): a resource of the program named
 * PJ_FILETYPES_RESOURCE, UTF-8 text - the line "fire fileTypes 1", then a line per type of tab-separated name=value fields (id, extensions - blank-separated -,
 * mimeType, name, progId, iconId, group, subClassOf, openWithOnly); in a value \ tab, line feed and carriage return are written \\, \t, \n, \r.
 * NULL: the project declares none. */
#define PJ_FILETYPES_RESOURCE "fire:fileTypes"
static void pjFileTypeField(FcBuf* b, const char* name, const char* value, bool first) {
    const char* q;
    if (!first) fcBufChar(b, '\t');
    fcBufStr(b, name);
    fcBufChar(b, '=');
    for (q = value ? value : ""; *q; q++) {
        if (*q == '\\') fcBufStr(b, "\\\\");
        else if (*q == '\t') fcBufStr(b, "\\t");
        else if (*q == '\n') fcBufStr(b, "\\n");
        else if (*q == '\r') fcBufStr(b, "\\r");
        else fcBufChar(b, *q);
    }
}
static const char* pjFileTypesData(FcCtx* c, const PjProject* p) {
    FcBuf b = {0};
    int i;
    if (!p || !p->fileTypes || p->fileTypes->count == 0) return NULL;
    fcBufStr(&b, "fire fileTypes 1\n");
    for (i = 0; i < p->fileTypes->count; i++) {
        const PjFileType* t = (const PjFileType*)p->fileTypes->items[i];
        pjFileTypeField(&b, "id", pjFileTypeId(c, t), true);
        pjFileTypeField(&b, "extensions", fgJoin(c, t->extensions, " "), false);
        pjFileTypeField(&b, "mimeType", t->mimeType, false);
        pjFileTypeField(&b, "name", t->name, false);
        pjFileTypeField(&b, "progId", pjFileTypeProgId(c, p, t), false);
        pjFileTypeField(&b, "iconId", fcFmt(c, "%d", pjFileTypeIconId(t, i)), false);
        pjFileTypeField(&b, "group", t->group, false);
        pjFileTypeField(&b, "subClassOf", t->subClassOf, false);
        pjFileTypeField(&b, "openWithOnly", t->openWithOnly ? "true" : "false", false);
        fcBufChar(&b, '\n');
    }
    return fcBufDone(c, &b);
}
/* the problems of a project */
/* (gxSparkValidate: a file of the project) */
static bool pjExistsBelow(void* dir, const char* rel) {
    FcCtx t;
    bool r;
    if (!dir) return true;
    fcCtxInit(&t);
    r = nbFileExists(nbCombine(&t, (const char*)dir, rel));
    fcCtxFree(&t);
    return r;
}
static FcList* pjProjectValidate(FcCtx* c, const PjProject* p) {
    FcList* problems = fcListNew(c);
    int i;
    if (p->format != 1) fcListAdd(c, problems, (void*)fcFmt(c, "Unknown format %d (this version reads %d).", p->format, 1));
    if (pjIsWhite(p->name)) fcListAdd(c, problems, (void*)"'name' is missing.");
    else if (strchr(p->name, '/') || strstr(p->name, "\xC0\x80")) fcListAdd(c, problems, (void*)fcFmt(c, "The name '%s' has characters that a file name cannot have.", p->name));
    pjSettingsValidate(c, p->settings, problems);
    pjActionsValidate(c, p->buildActionKeys, p->buildActionValues, problems);
    pjAutomationValidate(c, p->automation, problems);
    if (p->publish) pjPublishValidate(c, p->publish, problems);
    if (p->fileTypes)
        for (i = 0; i < p->fileTypes->count; i++) {
            const PjFileType* t = (const PjFileType*)p->fileTypes->items[i];
            int k;
            if (!t->mimeType || !strchr(t->mimeType, '/') || strpbrk(t->mimeType, " ;\"<>&"))
                fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: 'mimeType' is a MIME type, e.g. \"text/x-fire\".", i));
            if (t->extensions->count == 0) fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: 'extension' (or 'extensions') is missing.", i));
            for (k = 0; k < t->extensions->count; k++) {
                const char* x = (const char*)t->extensions->items[k];
                if (!x || strlen(x) < 2 || strpbrk(x + 1, "/\\*?[]. ;\"<>&"))
                    fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: '%s' is not an extension (\".fire\").", i, x ? x : ""));
            }
            if (t->icon && *t->icon && !nbEndsWithI(t->icon, ".png") && !nbEndsWithI(t->icon, ".ico"))
                fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: the icon '%s' is no .png or .ico.", i, t->icon));
            if (t->iconId != 0 && (t->iconId < 2 || t->iconId > 32767))
                fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: 'iconId' %d is not the ID of an icon (2 to 32767; 1 is the icon of the program).", i, t->iconId));
            if (t->id && (!*t->id || strpbrk(t->id, " \t,;=\\/\"")))
                fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: the id '%s' is not a key (no blanks, no , ; = / \\ \").", i, t->id));
            if (t->progId && (!*t->progId || strlen(t->progId) > 39 || strpbrk(t->progId, " \t\\/\"") || isdigit((unsigned char)t->progId[0])))
                fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: '%s' is not a ProgID (at most 39 characters, no blanks or slashes, not starting with a digit).", i, t->progId));
            for (k = 0; k < i; k++) {
                const PjFileType* o = (const PjFileType*)p->fileTypes->items[k];
                int a = pjFileTypeIconId(t, i), b = pjFileTypeIconId(o, k);
                if (pjIEq(pjFileTypeId(c, o), pjFileTypeId(c, t))) fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: the id '%s' is that of fileTypes[%d] (give one of them an 'id').", i, pjFileTypeId(c, t), k));
                if (a != 0 && a == b) fcListAdd(c, problems, (void*)fcFmt(c, "fileTypes[%d]: the icon ID %d is that of fileTypes[%d] (give one of them another 'iconId').", i, a, k));
            }
        }
    if (p->type == PJ_LIBRARY) {
        const char* import = pjImportName(c, p);
        if (!pjIsImportName(import)) fcListAdd(c, problems, (void*)fcFmt(c, "The import name '%s' is not a name (letters, digits and '_', starting with a letter; parts may be joined by dots).", import));
        else if (!p->standard && pjIsReservedImport(import)) fcListAdd(c, problems, (void*)fcFmt(c, "The import name '%s' belongs to the compiler; set 'import' to another name.", import));
    }
    for (i = 0; i < p->references->count; i++) {
        const PjReference* r = (const PjReference*)p->references->items[i];
        if (pjRefIsProject(r) == (r->package && *r->package)) fcListAdd(c, problems, (void*)"A reference names either a 'project' or a 'package'.");
    }
    /* what the project adds to forge and spark (project/generators.c): generators are classes of a library */
    if (p->generators) {
        FcList* decls = gxParseDecls(c, p->generators, "", problems);
        if (decls->count > 0 && p->type != PJ_LIBRARY) fcListAdd(c, problems, (void*)"'generators' belong to a library: a program has no classes others can run.");
    }
    if (p->spark) gxSparkValidate(c, p->spark, problems, pjExistsBelow, (void*)p->directory);
    return problems;
}

/* ---- FireSolution ---- */
static PjSolution* pjSolutionLoad(FcCtx* c, const char* path) {
    const char* full = pjFull(c, path, ".");
    const char* text = pjReadAllText(c, full);
    PjJson j = { c, "solution", full };
    FjError error;
    FjValue* root;
    PjSolution* s;
    if (!text) pjThrow(c, fcFmt(c, "Cannot read '%s': the file does not exist or cannot be opened.", full));
    root = fjParse(c, text, &error, NULL);
    if (!root) pjInvalid(&j, fjErrorText(c, &error));
    if (root->kind == FJK_NULL) pjThrow(c, fcFmt(c, "The solution file '%s' is empty.", full));
    if (root->kind != FJK_OBJECT) pjBadValue(&j, root, "an object that describes a solution", "$");
    s = (PjSolution*)fcAlloc(c, sizeof *s);
    s->format = pjInt(&j, root, "format", "$", 1);
    s->name = pjStr(&j, root, "name", "$");
    if (!s->name) s->name = "";
    s->projects = pjStrList(&j, root, "projects", "$");
    if (!s->projects) s->projects = fcListNew(c);
    s->folders = pjStrList(&j, root, "folders", "$");
    if (!s->folders) s->folders = fcListNew(c);
    s->startup = pjStr(&j, root, "startup", "$");
    s->settings = pjReadSettings(&j, pjProp(root, "settings"), "$.settings");
    s->notes = pjStr(&j, root, "notes", "$");
    pjReadActions(&j, pjProp(root, "buildActions"), &s->buildActionKeys, &s->buildActionValues);
    s->automation = pjReadAutomation(&j, pjProp(root, "automation"));
    s->filePath = full;
    s->directory = fcDirectoryName(c, full);
    if (pjIsWhite(s->name)) s->name = pjStem(c, full);
    return s;
}

/* ---- the folders of a build (docs/tools/projects.md "Build folders") ----
 *   out/<tag>/           the program, its libraries and assets: the last build
 *   out/natives-<tag>/   the natives of the project for the VM; c/: the C of the program (`--keep`)
 *   obj/<tag>/<type>/    the objects and the stamp of a type of build: release, performance, quick, vm (in obj/debug/: native, vm)
 * `<tag>` is `debug` for the mode debug, else the target and its processor (linux-x64); a target that is no operating system, or of a
 * fire.native.json, has its name (esp32). */
static const char* pjBuildTag(FcCtx* c, const char* mode, const FgTarget* target, const NbToolchain* toolchain) {   /* (target NULL: a program that carries the VM) */
    if (mode && pjIEq(mode, "debug")) return "debug";
    if (!target) return fcFmt(c, "%s-%s", fgHostTarget()->name, nbHostArch());
    if (streq0(target->name, "windows") || streq0(target->name, "linux") || streq0(target->name, "macos"))
        return fcFmt(c, "%s-%s", target->name, toolchain ? nbToolchainArch(c, toolchain) : nbHostArch());
    return target->name;
}
static const char* pjOutputFolder(FcCtx* c, const char* projectDirectory, const char* tag) { return nbCombine(c, nbCombine(c, projectDirectory, "out"), tag); }
static const char* pjNativesFolder(FcCtx* c, const char* projectDirectory, const char* tag) { return nbCombine(c, nbCombine(c, projectDirectory, "out"), fcFmt(c, "natives-%s", tag)); }
/* (type NULL: that of a native build in this mode) */
static const char* pjObjectFolder(FcCtx* c, const char* projectDirectory, const char* tag, const char* type, const char* mode, int quick) {
    if (!type) type = streq0(tag, "debug") ? "native" : quick >= 0 ? "quick" : mode && pjIEq(mode, "performance") ? "performance" : "release";
    return nbCombine(c, nbCombine(c, nbCombine(c, projectDirectory, "obj"), tag), type);
}
/* the program in it with the extension of the target (a character a file name cannot have - on Linux '/' and NUL - becomes '_') */
static const char* pjProgramPath(FcCtx* c, const char* projectDirectory, const char* projectName, const char* tag, const char* extension) {
    return nbCombine(c, pjOutputFolder(c, projectDirectory, tag), fcFmt(c, "%s%s", pjReplaceChar(c, projectName, '/', '_'), extension));
}
