/* native/forge/project/manifest.c - the description of a package, `package.json`: reading, checking (the patterns of names, versions, the sources and
 * headers of the natives per platform) and writing. It is written indented by two spaces, without what is not set, with only what JSON demands escaped;
 * an entry of a source list with a build order stands on one line. The same description always gives the same bytes. */

/* PackageNative: what the generator reads of it (FgPkgNativeM) and the rest */
typedef struct PkNative { FgPkgNativeM m; FcList* libraries /* FgKeyed (const char*) */; const char* reset; } PkNative;
typedef struct PkImport {
    const char* name; bool standard; const char* prelude; FcList* requires; PkNative* native;
    FcList* resourceKeys; FcList* resourceValues;   /* NULL: none */
    FcList* drivers; int serializable /* -1: null */;
} PkImport;
typedef struct PkManifest {
    int format; const char* name; const char* version; const char* author; const char* description; const char* license; const char* homepage;
    FcList* dependencies; FcList* imports /* PkImport* */; const char* templates; FcList* documents /* NULL: none */;
    const FjValue* generators; const FjValue* spark;   /* (`generators`, `spark` at the top level: project/generators.c; NULL: none - written only when there are some) */
} PkManifest;

static FgSrcList* pkSrcListNew(FcCtx* c) { FgSrcList* l = (FgSrcList*)fcAlloc(c, sizeof *l); l->files = fcListNew(c); l->orders = fcListNew(c); return l; }
static void pkSrcAdd(FcCtx* c, FgSrcList* l, const char* file, int order) { fcListAdd(c, l->files, (void*)file); fcListAdd(c, l->orders, FC_IVAL(order)); }
/* NativeSourceList.Map: every entry mapped, the orders kept (OrderOf: the order of the entry's name, the last one set) */
static FgSrcList* pkSrcMap(FcCtx* c, const FgSrcList* l, const char* (*map)(void* state, const char* path), void* state) {
    FgSrcList* r = pkSrcListNew(c);
    int i;
    for (i = 0; i < l->files->count; i++) pkSrcAdd(c, r, map(state, (const char*)l->files->items[i]), fgSrcOrderOf(l, (const char*)l->files->items[i]));
    return r;
}
static PkNative* pkNativeNew(FcCtx* c) {
    PkNative* n = (PkNative*)fcAlloc(c, sizeof *n);
    n->m.sources = pkSrcListNew(c);
    n->m.platformSources = fcListNew(c);
    n->m.platforms = fcListNew(c);
    n->m.linkLibraries = fcListNew(c);
    n->m.functions = fcListNew(c);
    n->m.bridge = fcListNew(c);
    n->m.exceptions = fcListNew(c);
    n->m.uses = fcListNew(c);
    n->m.headers = fcListNew(c);
    n->m.units = fcListNew(c);
    n->libraries = fcListNew(c);
    return n;
}
static PkImport* pkImportNew(FcCtx* c, const char* name) {
    PkImport* i = (PkImport*)fcAlloc(c, sizeof *i);
    i->name = name; i->requires = fcListNew(c); i->serializable = -1;
    return i;
}
static PkManifest* pkManifestNew(FcCtx* c) {
    PkManifest* m = (PkManifest*)fcAlloc(c, sizeof *m);
    m->format = 1; m->name = ""; m->version = ""; m->author = ""; m->description = ""; m->license = ""; m->homepage = "";
    m->dependencies = fcListNew(c); m->imports = fcListNew(c);
    return m;
}

/* ---- Utf8JsonWriter, indented ---- */
typedef struct PkW { FcBuf b; int depth; bool first[64]; bool afterName; } PkW;
static void pkWIndent(PkW* w) { int i; fcBufChar(&w->b, '\n'); for (i = 0; i < w->depth; i++) fcBufStr(&w->b, "  "); }
/* before a value: the list separator and the new line, unless it follows its property name */
static void pkWBefore(PkW* w, bool raw) {
    if (w->afterName) { w->afterName = false; return; }
    if (w->depth == 0) return;
    if (!w->first[w->depth]) fcBufChar(&w->b, ',');
    w->first[w->depth] = false;
    if (!raw) pkWIndent(w);
}
static void pkWStart(PkW* w, char open) { pkWBefore(w, false); fcBufChar(&w->b, open); w->depth++; w->first[w->depth] = true; }
static void pkWEnd(PkW* w, char close) {
    bool empty = w->first[w->depth];
    w->depth--;
    if (!empty) pkWIndent(w);
    fcBufChar(&w->b, close);
}
static void pkWName(PkW* w, const char* name) {
    if (!w->first[w->depth]) fcBufChar(&w->b, ',');
    w->first[w->depth] = false;
    pkWIndent(w);
    fjEscape(&w->b, name, true);
    fcBufStr(&w->b, ": ");
    w->afterName = true;
}
static void pkWStr(PkW* w, const char* s) { pkWBefore(w, false); fjEscape(&w->b, s ? s : "", true); }
static void pkWInt(PkW* w, int n) { pkWBefore(w, false); fcBufFmt(&w->b, "%d", n); }
static void pkWBool(PkW* w, bool v) { pkWBefore(w, false); fcBufStr(&w->b, v ? "true" : "false"); }
static void pkWRaw(PkW* w, const char* raw) { pkWBefore(w, true); fcBufStr(&w->b, raw); }
/* a JSON value as it was read (`generators`, `spark`), indented like the rest */
static void pkWValue(PkW* w, const FjValue* v) {
    int i;
    switch (v->kind) {
        case FJK_OBJECT:
            pkWStart(w, '{');
            for (i = 0; i < v->items->count; i++) { pkWName(w, (const char*)v->names->items[i]); pkWValue(w, (const FjValue*)v->items->items[i]); }
            pkWEnd(w, '}');
            return;
        case FJK_ARRAY:
            pkWStart(w, '[');
            for (i = 0; i < v->items->count; i++) pkWValue(w, (const FjValue*)v->items->items[i]);
            pkWEnd(w, ']');
            return;
        case FJK_STRING: pkWStr(w, v->text); return;
        default: pkWBefore(w, false); fcBufStr(&w->b, v->kind == FJK_NUMBER ? v->text : v->kind == FJK_TRUE ? "true" : v->kind == FJK_FALSE ? "false" : "null"); return;
    }
}
static void pkWStrList(PkW* w, const FcList* l) {
    int i;
    pkWStart(w, '[');
    for (i = 0; l && i < l->count; i++) pkWStr(w, (const char*)l->items[i]);
    pkWEnd(w, ']');
}
/* NativeSourceListConverter.Write */
static void pkWSrcList(FcCtx* c, PkW* w, const FgSrcList* l) {
    int i;
    pkWStart(w, '[');
    for (i = 0; i < l->files->count; i++) {
        const char* f = (const char*)l->files->items[i];
        int o = fgSrcOrderOf(l, f);
        if (o != INT_MIN) {
            FcBuf e = {0};
            fcBufStr(&e, "");
            fjEscape(&e, f, true);
            pkWRaw(w, fcFmt(c, "{ \"file\": %s, \"order\": %d }", fcBufDone(c, &e), o));
        } else pkWStr(w, f);
    }
    pkWEnd(w, ']');
}
static void pkWFunctions(PkW* w, const FcList* l) {
    int i;
    pkWStart(w, '[');
    for (i = 0; i < l->count; i++) {
        const FgPkgFn* fn = (const FgPkgFn*)l->items[i];
        pkWStart(w, '{');
        pkWName(w, "name"); pkWStr(w, fn->name);
        pkWName(w, "arguments"); pkWInt(w, fn->arguments);
        pkWName(w, "cpp"); pkWStr(w, fn->cpp);
        if (fn->cfn) { pkWName(w, "c"); pkWStr(w, fn->cfn); }
        pkWName(w, "needsList"); pkWBool(w, fn->needsList);
        pkWName(w, "returnsReference"); pkWBool(w, fn->returnsReference);
        pkWName(w, "host"); pkWBool(w, fn->host);
        if (fn->returns) { pkWName(w, "returns"); pkWStr(w, fn->returns); }
        if (fn->parameters) { pkWName(w, "parameters"); pkWStrList(w, fn->parameters); }
        if (fn->capability) { pkWName(w, "capability"); pkWStr(w, fn->capability); }
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
}
static void pkWNative(FcCtx* c, PkW* w, const PkNative* n) {
    int i;
    pkWStart(w, '{');
    if (n->m.language) { pkWName(w, "language"); pkWStr(w, n->m.language); }
    pkWName(w, "sources"); pkWSrcList(c, w, n->m.sources);
    pkWName(w, "platformSources"); pkWStart(w, '{');
    for (i = 0; i < n->m.platformSources->count; i++) { const FgKeyed* k = (const FgKeyed*)n->m.platformSources->items[i]; pkWName(w, k->key); pkWSrcList(c, w, (const FgSrcList*)k->value); }
    pkWEnd(w, '}');
    pkWName(w, "platforms"); pkWStrList(w, n->m.platforms);
    pkWName(w, "libraries"); pkWStart(w, '{');
    for (i = 0; i < n->libraries->count; i++) { const FgKeyed* k = (const FgKeyed*)n->libraries->items[i]; pkWName(w, k->key); pkWStr(w, (const char*)k->value); }
    pkWEnd(w, '}');
    pkWName(w, "linkLibraries"); pkWStart(w, '{');
    for (i = 0; i < n->m.linkLibraries->count; i++) { const FgKeyed* k = (const FgKeyed*)n->m.linkLibraries->items[i]; pkWName(w, k->key); pkWStrList(w, (const FcList*)k->value); }
    pkWEnd(w, '}');
    pkWName(w, "functions"); pkWFunctions(w, n->m.functions);
    pkWName(w, "bridge"); pkWFunctions(w, n->m.bridge);
    pkWName(w, "exceptions"); pkWStrList(w, n->m.exceptions);
    pkWName(w, "threadSafe"); pkWBool(w, n->m.threadSafe);
    if (n->m.capability) { pkWName(w, "capability"); pkWStr(w, n->m.capability); }
    if (n->reset) { pkWName(w, "reset"); pkWStr(w, n->reset); }
    pkWName(w, "uses"); pkWStart(w, '[');
    for (i = 0; i < n->m.uses->count; i++) {
        const FgNativeUse* u = (const FgNativeUse*)n->m.uses->items[i];
        if (u->platforms->count == 0) pkWStr(w, u->import);
        else { pkWStart(w, '{'); pkWName(w, "import"); pkWStr(w, u->import); pkWName(w, "platforms"); pkWStrList(w, u->platforms); pkWEnd(w, '}'); }
    }
    pkWEnd(w, ']');
    pkWName(w, "headers"); pkWStrList(w, n->m.headers);
    if (n->m.units->count > 0) { pkWName(w, "units"); pkWStrList(w, n->m.units); }   /* (forge-c only, D8: written only when there are some) */
    pkWEnd(w, '}');
}
/* the manifest as JSON (package.json of a .fpk) */
static const char* pkManifestToJson(FcCtx* c, const PkManifest* m) {
    PkW w;
    int i, k;
    memset(&w, 0, sizeof w);
    fcBufStr(&w.b, "");
    pkWStart(&w, '{');
    pkWName(&w, "format"); pkWInt(&w, m->format);
    pkWName(&w, "name"); pkWStr(&w, m->name);
    pkWName(&w, "version"); pkWStr(&w, m->version);
    pkWName(&w, "author"); pkWStr(&w, m->author);
    pkWName(&w, "description"); pkWStr(&w, m->description);
    pkWName(&w, "license"); pkWStr(&w, m->license);
    pkWName(&w, "homepage"); pkWStr(&w, m->homepage);
    pkWName(&w, "dependencies"); pkWStrList(&w, m->dependencies);
    pkWName(&w, "imports"); pkWStart(&w, '[');
    for (i = 0; i < m->imports->count; i++) {
        const PkImport* imp = (const PkImport*)m->imports->items[i];
        pkWStart(&w, '{');
        pkWName(&w, "name"); pkWStr(&w, imp->name);
        pkWName(&w, "standard"); pkWBool(&w, imp->standard);
        if (imp->prelude) { pkWName(&w, "prelude"); pkWStr(&w, imp->prelude); }
        pkWName(&w, "requires"); pkWStrList(&w, imp->requires);
        if (imp->native) { pkWName(&w, "native"); pkWNative(c, &w, imp->native); }
        if (imp->resourceKeys) {
            pkWName(&w, "resources"); pkWStart(&w, '{');
            for (k = 0; k < imp->resourceKeys->count; k++) { pkWName(&w, (const char*)imp->resourceKeys->items[k]); pkWStr(&w, (const char*)imp->resourceValues->items[k]); }
            pkWEnd(&w, '}');
        }
        if (imp->drivers) { pkWName(&w, "drivers"); pkWStrList(&w, imp->drivers); }
        if (imp->serializable >= 0) { pkWName(&w, "serializable"); pkWBool(&w, imp->serializable == 1); }
        pkWEnd(&w, '}');
    }
    pkWEnd(&w, ']');
    if (m->templates) { pkWName(&w, "templates"); pkWStr(&w, m->templates); }
    if (m->documents) { pkWName(&w, "documents"); pkWStrList(&w, m->documents); }
    if (m->generators) { pkWName(&w, "generators"); pkWValue(&w, m->generators); }
    if (m->spark) { pkWName(&w, "spark"); pkWValue(&w, m->spark); }
    pkWEnd(&w, '}');
    return fcBufDone(c, &w.b);
}

/* ---- a manifest read (the names as they are written: camelCase, no other case; `path`: where the object stands, "" the whole file) ---- */
typedef struct PkSource { FcCtx* c; const char* file; } PkSource;
_Noreturn static void pkInvalid(PkSource* r, const char* message) { pkThrow(r->c, fcFmt(r->c, "The package description '%s' is not valid: %s", r->file, message)); }
_Noreturn static void pkBadValue(PkSource* r, const FjValue* v, const char* expected, const char* path) { pkInvalid(r, fjExpected(r->c, v, expected, path)); }
static const char* pkAt(PkSource* r, const char* path, const char* name) { return *path ? fcFmt(r->c, "%s.%s", path, name) : name; }
/* a member that is there and not null, of the kind it must have; else NULL */
static FjValue* pkMember(PkSource* r, const FjValue* o, const char* name, const char* path, FjKind kind, const char* expected) {
    FjValue* v = fjProp(o, name);
    if (!v || v->kind == FJK_NULL) return NULL;
    if (v->kind != kind) pkBadValue(r, v, expected, pkAt(r, path, name));
    return v;
}
static const char* pkStr(PkSource* r, const FjValue* o, const char* name, const char* path, const char* otherwise) {
    FjValue* v = pkMember(r, o, name, path, FJK_STRING, "a string");
    return v ? v->text : otherwise;
}
static int pkBool(PkSource* r, const FjValue* o, const char* name, const char* path, int otherwise) {
    FjValue* v = fjProp(o, name);
    if (!v || v->kind == FJK_NULL) return otherwise;
    if (v->kind != FJK_TRUE && v->kind != FJK_FALSE) pkBadValue(r, v, "true or false", pkAt(r, path, name));
    return v->kind == FJK_TRUE;
}
static int pkInt(PkSource* r, const FjValue* o, const char* name, const char* path, int otherwise) {
    FjValue* v = fjProp(o, name);
    int x;
    if (!v || v->kind == FJK_NULL) return otherwise;
    if (!fjTryGetInt32(v, &x)) pkBadValue(r, v, "a whole number", pkAt(r, path, name));
    return x;
}
/* the strings of a list */
static FcList* pkStrings(PkSource* r, const FjValue* v, const char* path) {
    FcList* l = fcListNew(r->c);
    int i;
    for (i = 0; i < v->items->count; i++) {
        FjValue* e = (FjValue*)v->items->items[i];
        if (e->kind != FJK_STRING) pkBadValue(r, e, "a string", fcFmt(r->c, "%s[%d]", path, i));
        fcListAdd(r->c, l, (void*)e->text);
    }
    return l;
}
static FcList* pkStrList(PkSource* r, const FjValue* o, const char* name, const char* path, bool nullable) {
    FjValue* v = pkMember(r, o, name, path, FJK_ARRAY, "a list of strings");
    return v ? pkStrings(r, v, pkAt(r, path, name)) : nullable ? NULL : fcListNew(r->c);
}
static FgSrcList* pkSrcList(PkSource* r, const FjValue* v, const char* path) {
    PjJson j;
    FgSrcList* l = NULL;
    if (!v || v->kind == FJK_NULL) return pkSrcListNew(r->c);
    j.c = r->c; j.what = "package"; j.file = r->file;
    FC_TRY(r->c) {
        l = pjSrcList(&j, v, path);
    } FC_CATCH(r->c) {
        /* ("The package file '...' is not valid: ..." of the reader of the project: the same as an error of a package) */
        const char* colon = strstr(r->c->err.message, "' is not valid: ");
        pkInvalid(r, colon ? colon + 16 : r->c->err.message);
    } FC_END_TRY;
    return l;
}
static FcList* pkKeyed(PkSource* r, const FjValue* o, const char* name, const char* path, int kind /* 0 source lists, 1 strings, 2 lists of strings */) {
    static const char* const expected[] = { "an object with a list of sources for each platform", "an object whose members are strings", "an object with a list of strings for each platform" };
    const FjValue* v = pkMember(r, o, name, path, FJK_OBJECT, expected[kind]);
    FcList* l = fcListNew(r->c);
    int i;
    if (!v) return l;
    path = pkAt(r, path, name);
    for (i = 0; i < v->names->count; i++) {
        FgKeyed* k = NULL;
        FjValue* x = (FjValue*)v->items->items[i];
        const char* key = (const char*)v->names->items[i];
        int n;
        for (n = 0; n < l->count; n++) if (streq0(((FgKeyed*)l->items[n])->key, key)) k = (FgKeyed*)l->items[n];
        if (!k) { k = (FgKeyed*)fcAlloc(r->c, sizeof *k); k->key = key; fcListAdd(r->c, l, k); }
        if (kind == 0) k->value = pkSrcList(r, x, pkAt(r, path, key));
        else if (kind == 1) { if (x->kind != FJK_STRING) pkBadValue(r, x, "a string", pkAt(r, path, key)); k->value = (void*)x->text; }
        else { if (x->kind != FJK_ARRAY) pkBadValue(r, x, "a list of strings", pkAt(r, path, key)); k->value = pkStrings(r, x, pkAt(r, path, key)); }
    }
    return l;
}
static FcList* pkFunctions(PkSource* r, const FjValue* o, const char* name, const char* path) {
    const FjValue* v = pkMember(r, o, name, path, FJK_ARRAY, "a list of native functions");
    FcList* l = fcListNew(r->c);
    int i;
    if (!v) return l;
    for (i = 0; i < v->items->count; i++) {
        FjValue* e = (FjValue*)v->items->items[i];
        FgPkgFn* fn = (FgPkgFn*)fcAlloc(r->c, sizeof *fn);
        const char* at = fcFmt(r->c, "%s[%d]", pkAt(r, path, name), i);
        if (e->kind != FJK_OBJECT) pkBadValue(r, e, "an object that describes a native function", at);
        fn->name = pkStr(r, e, "name", at, "");
        fn->arguments = pkInt(r, e, "arguments", at, 0);
        fn->cpp = pkStr(r, e, "cpp", at, "");
        fn->cfn = pkStr(r, e, "c", at, NULL);
        fn->needsList = pkBool(r, e, "needsList", at, 0) == 1;
        fn->returnsReference = pkBool(r, e, "returnsReference", at, 0) == 1;
        fn->host = pkBool(r, e, "host", at, 0) == 1;
        fn->returns = pkStr(r, e, "returns", at, NULL);
        fn->parameters = pkStrList(r, e, "parameters", at, true);
        fn->capability = pkStr(r, e, "capability", at, NULL);
        fcListAdd(r->c, l, fn);
    }
    return l;
}
static PkNative* pkNativeParse(PkSource* r, const FjValue* v, const char* path) {
    FcCtx* c = r->c;
    PkNative* n = pkNativeNew(c);
    FjValue* x;
    int i;
    n->m.language = pkStr(r, v, "language", path, NULL);
    n->m.isC = n->m.language && streq0(n->m.language, "c");
    n->m.sources = pkSrcList(r, fjProp(v, "sources"), pkAt(r, path, "sources"));
    n->m.platformSources = pkKeyed(r, v, "platformSources", path, 0);
    n->m.platforms = pkStrList(r, v, "platforms", path, false);
    n->libraries = pkKeyed(r, v, "libraries", path, 1);
    n->m.linkLibraries = pkKeyed(r, v, "linkLibraries", path, 2);
    n->m.functions = pkFunctions(r, v, "functions", path);
    n->m.bridge = pkFunctions(r, v, "bridge", path);
    n->m.exceptions = pkStrList(r, v, "exceptions", path, false);
    n->m.threadSafe = pkBool(r, v, "threadSafe", path, 0) == 1;
    n->m.capability = pkStr(r, v, "capability", path, NULL);
    n->reset = pkStr(r, v, "reset", path, NULL);
    if ((x = pkMember(r, v, "uses", path, FJK_ARRAY, "a list of imports")) != NULL)
        for (i = 0; i < x->items->count; i++) {
            FjValue* e = (FjValue*)x->items->items[i];
            FgNativeUse* u = (FgNativeUse*)fcAlloc(c, sizeof *u);
            const char* at = fcFmt(c, "%s.uses[%d]", path, i);
            u->platforms = fcListNew(c);
            if (e->kind == FJK_STRING) u->import = e->text;
            else if (e->kind == FJK_OBJECT) {
                FjValue* im = pjProp(e, "import");
                FjValue* pl = pjProp(e, "platforms");
                if (im && im->kind != FJK_STRING) pkBadValue(r, im, "the name of an import", pkAt(r, at, "import"));
                if (!im || pjIsWhite(im->text)) pkInvalid(r, fcFmt(c, "'%s' needs 'import'.", at));
                u->import = im->text;
                if (pl && pl->kind != FJK_NULL) {
                    if (pl->kind != FJK_ARRAY) pkBadValue(r, pl, "a list of strings", pkAt(r, at, "platforms"));
                    u->platforms = pkStrings(r, pl, pkAt(r, at, "platforms"));
                }
            } else pkBadValue(r, e, "\"import\" or { \"import\": \"name\", \"platforms\": [ \"posix\", ... ] }", at);
            fcListAdd(c, n->m.uses, u);
        }
    n->m.headers = pkStrList(r, v, "headers", path, false);
    n->m.units = pkStrList(r, v, "units", path, false);
    return n;
}
/* the text of a package.json; `file`: how a message names it */
static PkManifest* pkManifestParse(FcCtx* c, const char* json, const char* file) {
    PkSource read, *r = &read;
    FjError error;
    FjValue* root = fjParse(c, json, &error, NULL);
    PkManifest* m;
    FjValue* x;
    int i;
    read.c = c; read.file = file;
    if (!root) pkInvalid(r, fjErrorText(c, &error));
    if (root->kind == FJK_NULL) pkThrow(c, fcFmt(c, "The package description '%s' is empty.", file));
    if (root->kind != FJK_OBJECT) pkBadValue(r, root, "an object that describes a package", "");
    m = pkManifestNew(c);
    m->format = pkInt(r, root, "format", "", m->format);
    m->name = pkStr(r, root, "name", "", "");
    m->version = pkStr(r, root, "version", "", "");
    m->author = pkStr(r, root, "author", "", "");
    m->description = pkStr(r, root, "description", "", "");
    m->license = pkStr(r, root, "license", "", "");
    m->homepage = pkStr(r, root, "homepage", "", "");
    m->dependencies = pkStrList(r, root, "dependencies", "", false);
    if ((x = pkMember(r, root, "imports", "", FJK_ARRAY, "a list of imports")) != NULL)
        for (i = 0; i < x->items->count; i++) {
            FjValue* e = (FjValue*)x->items->items[i];
            const char* at = fcFmt(c, "imports[%d]", i);
            PkImport* imp;
            FjValue* y;
            if (e->kind != FJK_OBJECT) pkBadValue(r, e, "an object that describes an import", at);
            imp = pkImportNew(c, pkStr(r, e, "name", at, ""));
            imp->standard = pkBool(r, e, "standard", at, 0) == 1;
            imp->prelude = pkStr(r, e, "prelude", at, NULL);
            imp->requires = pkStrList(r, e, "requires", at, false);
            if ((y = pkMember(r, e, "native", at, FJK_OBJECT, "an object that describes the native part of an import")) != NULL) imp->native = pkNativeParse(r, y, pkAt(r, at, "native"));
            if ((y = pkMember(r, e, "resources", at, FJK_OBJECT, "an object whose members are strings")) != NULL) {
                int k;
                imp->resourceKeys = fcListNew(c); imp->resourceValues = fcListNew(c);
                for (k = 0; k < y->names->count; k++) {
                    const FjValue* file = (const FjValue*)y->items->items[k];
                    if (file->kind != FJK_STRING) pkBadValue(r, file, "a string", fcFmt(c, "%s.resources.%s", at, (const char*)y->names->items[k]));
                    fcListAdd(c, imp->resourceKeys, y->names->items[k]); fcListAdd(c, imp->resourceValues, (void*)file->text);
                }
            }
            imp->drivers = pkStrList(r, e, "drivers", at, true);
            imp->serializable = pkBool(r, e, "serializable", at, imp->serializable);
            fcListAdd(c, m->imports, imp);
        }
    m->templates = pkStr(r, root, "templates", "", NULL);
    m->documents = pkStrList(r, root, "documents", "", true);
    if ((x = fjProp(root, "generators")) != NULL && x->kind != FJK_NULL) m->generators = x;
    if ((x = fjProp(root, "spark")) != NULL && x->kind != FJK_NULL) m->spark = x;
    return m;
}

/* ---- Validate ---- */
static bool pkIsName(const char* s) {   /* ^[A-Za-z0-9][A-Za-z0-9._-]*$ */
    const char* p = s;
    if (!s || !isalnum((unsigned char)*p) || (unsigned char)*p >= 0x80) return false;
    for (p++; *p; p++) if (!(isalnum((unsigned char)*p) || *p == '.' || *p == '_' || *p == '-') || (unsigned char)*p >= 0x80) return false;
    return true;
}
/* Is it a version (SemVer)? White space around a number and a sign are allowed */
static bool pkIsVersion(FcCtx* c, const char* text) {
    const char* t;
    const char* dash;
    FcList* parts;
    int i;
    if (pjIsWhite(text)) return false;
    t = pjTrim(c, text);
    dash = strchr(t, '-');
    parts = fgSplit(c, dash ? fcStrN(c, t, (size_t)(dash - t)) : t, '.');
    for (i = 0; i < parts->count; i++) {
        const char* p = (const char*)parts->items[i];
        long long n = 0;
        bool neg = false, digits = false;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '+' || *p == '-') neg = *p++ == '-';
        while (isdigit((unsigned char)*p)) { n = n * 10 + (*p++ - '0'); digits = true; if (n > 2147483648LL) return false; }
        while (*p == ' ' || *p == '\t') p++;
        if (*p || !digits || (neg && n > 0) || n > 2147483647LL) return false;
    }
    return true;
}
typedef bool (*PkExists)(void* state, const char* path);
static FcList* pkValidate(FcCtx* c, const PkManifest* m, PkExists exists, void* state) {
    FcList* problems = fcListNew(c);
    FcDict* seen = fcDictNew(c, FC_KEY_STR);
    int i, k;
    if (m->format != 1) fcListAdd(c, problems, (void*)fcFmt(c, "Unknown format %d (this version of ember reads 1).", m->format));
    if (!pkIsName(m->name)) fcListAdd(c, problems, (void*)"'name' is missing or has characters other than letters, digits, '.', '_' and '-'.");
    if (!pkIsVersion(c, m->version)) fcListAdd(c, problems, (void*)"'version' is missing or not a version (1.2.3).");
    if (m->imports->count == 0) fcListAdd(c, problems, (void*)"The package needs at least one entry in 'imports'.");
    for (i = 0; i < m->imports->count; i++) {
        const PkImport* imp = (const PkImport*)m->imports->items[i];
        const char* where = fcFmt(c, "Import '%s': ", imp->name);
        if (!pjIsImportName(imp->name)) { fcListAdd(c, problems, (void*)fcFmt(c, "Import name '%s' is not a name (letters, digits and '_', starting with a letter; parts may be joined by dots).", imp->name)); continue; }
        if (!imp->standard && pjIsReservedImport(imp->name)) fcListAdd(c, problems, (void*)fcFmt(c, "%sthis name belongs to the compiler.", where));
        if (!fcSetAdd(seen, pjLower(c, imp->name))) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe name is used twice.", where));
        if (pjIsWhite(imp->prelude) && !imp->native) fcListAdd(c, problems, (void*)fcFmt(c, "%sneeds a 'prelude' and/or a 'native' part.", where));
        if (!pjIsWhite(imp->prelude) && exists && !exists(state, imp->prelude)) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe prelude '%s' does not exist.", where, imp->prelude));
        if (imp->resourceKeys)
            for (k = 0; k < imp->resourceKeys->count; k++) {
                const char* name = (const char*)imp->resourceKeys->items[k];
                const char* file = (const char*)imp->resourceValues->items[k];
                FcList* parts = fgSplit(c, pjReplaceChar(c, name, '\\', '/'), '/');
                bool bad = name[0] == '/';
                int n;
                if (pjIsWhite(imp->prelude)) { fcListAdd(c, problems, (void*)fcFmt(c, "%shas resources but no prelude that uses them.", where)); break; }
                for (n = 0; n < parts->count; n++) if (streq0((const char*)parts->items[n], "..") || !*(const char*)parts->items[n]) bad = true;
                if (bad) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe resource '%s' must be a path below the prelude's folder.", where, name));
                else if (exists && !exists(state, file)) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe resource '%s' ('%s') does not exist.", where, name, file));
            }
        if (imp->native) {
            const PkNative* n = imp->native;
            FcList* all = fcListNew(c);
            FcDict* functions = fcDictNew(c, FC_KEY_STR);
            if (n->m.sources->files->count == 0 && n->m.platformSources->count == 0 && n->libraries->count == 0)
                fcListAdd(c, problems, (void*)fcFmt(c, "%s'native' needs at least one file in 'sources' (or in 'platformSources' or 'libraries').", where));
            for (k = 0; k < n->m.sources->files->count; k++) fcListAdd(c, all, n->m.sources->files->items[k]);
            for (k = 0; k < n->m.platformSources->count; k++) { const FgSrcList* l = (const FgSrcList*)((FgKeyed*)n->m.platformSources->items[k])->value; int f; for (f = 0; f < l->files->count; f++) fcListAdd(c, all, l->files->items[f]); }
            for (k = 0; k < n->libraries->count; k++) fcListAdd(c, all, ((FgKeyed*)n->libraries->items[k])->value);
            for (k = 0; k < n->m.headers->count; k++) fcListAdd(c, all, n->m.headers->items[k]);
            for (k = 0; k < n->m.units->count; k++) fcListAdd(c, all, n->m.units->items[k]);
            for (k = 0; k < all->count; k++) if (exists && !exists(state, (const char*)all->items[k])) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe file '%s' does not exist.", where, (const char*)all->items[k]));
            if (n->m.language && !streq0(n->m.language, "c") && !streq0(n->m.language, "c++")) fcListAdd(c, problems, (void*)fcFmt(c, "%s'native.language' is '%s' (c or c++).", where, n->m.language));
            for (k = 0; k < n->m.functions->count; k++) {
                const FgPkgFn* fn = (const FgPkgFn*)n->m.functions->items[k];
                if (pjIsWhite(fn->name) || pjIsWhite(fgPkgFnSymbol(fn))) fcListAdd(c, problems, (void*)fcFmt(c, "%sa native function needs 'name' and '%s'.", where, n->m.isC ? "c" : "cpp"));
                else if (!fcSetAdd(functions, fn->name)) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe native function '%s' is declared twice.", where, fn->name));
                if (fn->arguments < 0 || fn->arguments > 16) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe native function '%s' takes %d arguments (0-16).", where, fn->name, fn->arguments));
            }
        }
    }
    if (m->documents)
        for (i = 0; i < m->documents->count; i++) {
            const char* d = (const char*)m->documents->items[i];
            if (pjIsWhite(d)) fcListAdd(c, problems, (void*)"'documents' has an empty entry.");
            else if (exists && !exists(state, d)) fcListAdd(c, problems, (void*)fcFmt(c, "The document '%s' does not exist.", d));
        }
    /* what the package adds to forge and spark (project/generators.c) */
    if (m->generators) {
        FcList* decls = gxParseDecls(c, m->generators, "", problems);
        for (i = 0; i < decls->count; i++) {
            const GxDecl* d = (const GxDecl*)decls->items[i];
            bool found = !d->import;
            for (k = 0; k < m->imports->count && !found; k++) if (pjIEq(((const PkImport*)m->imports->items[k])->name, d->import)) found = true;
            if (!found) fcListAdd(c, problems, (void*)fcFmt(c, "generators: the import '%s' of '%s' is not one of the package.", d->import, d->className));
        }
    }
    if (m->spark) gxSparkValidate(c, m->spark, problems, NULL, NULL);   /* (its files are checked with the project: the forge file of a pack lies elsewhere) */
    return problems;
}
/* pkIsDocumentName */
static bool pkIsDocumentName(FcCtx* c, const char* fileName) {
    const char* stem = pjStem(c, fileName);
    const char* ext = pjLower(c, pjExtension(c, fileName));
    static const char* const stems[] = { "README", "LICENSE", "LICENCE", "COPYING", "NOTICE", "AUTHORS" };
    size_t i;
    bool named = false;
    for (i = 0; i < 6; i++) if (pjIEq(stem, stems[i])) named = true;
    return named && (!*ext || streq0(ext, ".md") || streq0(ext, ".txt"));
}

/* ---- pkCheckIncludes / CheckAllPlatforms ---- */
typedef const char* (*PkRead)(void* state, const char* path);
static FcList* pkCheckIncludes(FcCtx* c, FcList* names, FcList* texts) {
    FcDict* position = fcDictNew(c, FC_KEY_STR);
    FcList* problems = fcListNew(c);
    int i, k;
    for (i = 0; i < names->count; i++) { const char* f = fgFileNameOf(c, (const char*)names->items[i]); if (!fcDictHas(position, f)) fcDictPut(position, f, FC_IVAL(i)); }
    for (i = 0; i < names->count; i++) {
        FcList* lines = fgLinesOf(c, (const char*)texts->items[i]);
        for (k = 0; k < lines->count; k++) {
            const char* line = (const char*)lines->items[k];
            const char* name;
            const char* after;
            int nameLen;
            void* at;
            const char* inc;
            if (!fgIncludeAt(line, line + strlen(line), true, &name, &nameLen, &after)) continue;
            inc = fcStrN(c, name, (size_t)nameLen);
            if (!fcDictTry(position, fgFileNameOf(c, inc), &at) || FC_VALI(at) <= i) continue;
            fcListAdd(c, problems, (void*)fcFmt(c, "%s:%d: #include \"%s\" is a source of the same package that is built after it - give '%s' a smaller build order (\"order\") than '%s', or list it before.",
                (const char*)names->items[i], k + 1, inc, (const char*)names->items[FC_VALI(at)], (const char*)names->items[i]));
        }
    }
    return problems;
}
static FcList* pkCheckAllPlatforms(FcCtx* c, const PkNative* n, PkRead read, void* state) {
    FcList* problems = fcListNew(c);
    int k, i, m;
    for (k = -1; k < n->m.platformSources->count; k++) {
        const char* key = k < 0 ? NULL : ((FgKeyed*)n->m.platformSources->items[k])->key;
        FcList* keys = fcListNew(c);
        FcList* files;
        FcList* names = fcListNew(c);
        FcList* texts = fcListNew(c);
        FcList* found;
        if (key) fcListAdd(c, keys, (void*)key);
        files = fgSourcesFor(c, &n->m, keys, false);
        for (i = 0; i < files->count; i++) { const char* t = read(state, (const char*)files->items[i]); if (t) { fcListAdd(c, names, files->items[i]); fcListAdd(c, texts, (void*)t); } }
        found = pkCheckIncludes(c, names, texts);
        for (i = 0; i < found->count; i++) {
            const char* p = (const char*)found->items[i];
            bool have = false;
            for (m = 0; m < problems->count; m++) if (streq0((const char*)problems->items[m], p) || fcStartsWith((const char*)problems->items[m], fcFmt(c, "%s (in a build for", p))) have = true;
            if (!have) fcListAdd(c, problems, (void*)(key ? fcFmt(c, "%s (in a build for '%s')", p, key) : p));
        }
    }
    return problems;
}
