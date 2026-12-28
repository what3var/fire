/* native/forge/linker.c - the linker of a single file: the prelude, the directives of a build
 * with their effects, `#import` with its preludes and natives, the type check, the bytecode compiler, the linked program; the floats of a program with
 * narrow floats made narrow once; and the store of the installed packages (the manifests `package.json` of `<store>/<package>/`,
 * read with a small JSON reader). A project, several files, -D or other widths: project/linkplan.c; a native target: gen/native.c. */

/* ---- a small JSON reader (the manifests) ---- */
typedef enum FcJsonKind { FJ_NULL, FJ_BOOL, FJ_NUM, FJ_STR, FJ_ARR, FJ_OBJ } FcJsonKind;
typedef struct FcJson { FcJsonKind kind; bool b; double n; const char* s; FcList* items; FcList* keys; } FcJson;
typedef struct FcJsonReader { FcCtx* c; const char* p; bool bad; } FcJsonReader;

static void fcJsonWs(FcJsonReader* j) { while (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r') j->p++; }
static FcJson* fcJsonValue(FcJsonReader* j);
static const char* fcJsonString(FcJsonReader* j) {
    FcBuf b = {0};
    if (*j->p != '"') { j->bad = true; return ""; }
    j->p++;
    fcBufStr(&b, "");
    while (*j->p && *j->p != '"') {
        if (*j->p == '\\') {
            j->p++;
            switch (*j->p) {
                case 'n': fcBufChar(&b, '\n'); break;
                case 't': fcBufChar(&b, '\t'); break;
                case 'r': fcBufChar(&b, '\r'); break;
                case 'b': fcBufChar(&b, '\b'); break;
                case 'f': fcBufChar(&b, '\f'); break;
                case 'u': {
                    unsigned v = 0;
                    int k;
                    for (k = 0; k < 4 && j->p[1]; k++) { char h = *++j->p; v = v * 16 + (unsigned)(h >= 'a' ? h - 'a' + 10 : h >= 'A' ? h - 'A' + 10 : h - '0'); }
                    fcBufUnit(&b, (uint16_t)v);
                    break;
                }
                default: fcBufChar(&b, *j->p); break;
            }
            if (*j->p) j->p++;
        } else {
            /* UTF-8 as fc8: each UTF-16 unit */
            const unsigned char* q = (const unsigned char*)j->p;
            uint32_t cp;
            int n = 1;
            if (*q < 0x80) cp = *q;
            else if ((*q & 0xE0) == 0xC0) { cp = *q & 0x1F; n = 2; }
            else if ((*q & 0xF0) == 0xE0) { cp = *q & 0x0F; n = 3; }
            else { cp = *q & 0x07; n = 4; }
            { int k; for (k = 1; k < n && q[k]; k++) cp = (cp << 6) | (q[k] & 0x3F); }
            if (cp >= 0x10000) { cp -= 0x10000; fcBufUnit(&b, (uint16_t)(0xD800 + (cp >> 10))); fcBufUnit(&b, (uint16_t)(0xDC00 + (cp & 0x3FF))); }
            else fcBufUnit(&b, (uint16_t)cp);
            j->p += n;
        }
    }
    if (*j->p == '"') j->p++; else j->bad = true;
    return fcBufDone(j->c, &b);
}
/* (nested deeper than FC_JSON_MAX_DEPTH: bad - a line of `[[[[...` must not take the stack, forge serve reads what any client sends) */
#define FC_JSON_MAX_DEPTH 512
static FcJson* fcJsonValueAt(FcJsonReader* j, int depth);
static FcJson* fcJsonValue(FcJsonReader* j) { return fcJsonValueAt(j, 0); }
static FcJson* fcJsonValueAt(FcJsonReader* j, int depth) {
    FcJson* v = (FcJson*)fcAlloc(j->c, sizeof *v);
    fcJsonWs(j);
    if ((*j->p == '{' || *j->p == '[') && depth >= FC_JSON_MAX_DEPTH) { j->bad = true; v->kind = FJ_NULL; return v; }
    if (*j->p == '{') {
        v->kind = FJ_OBJ; v->keys = fcListNew(j->c); v->items = fcListNew(j->c);
        j->p++;
        fcJsonWs(j);
        if (*j->p == '}') { j->p++; return v; }
        while (!j->bad) {
            const char* key;
            fcJsonWs(j);
            key = fcJsonString(j);
            fcJsonWs(j);
            if (*j->p != ':') { j->bad = true; break; }
            j->p++;
            fcListAdd(j->c, v->keys, (void*)key);
            fcListAdd(j->c, v->items, fcJsonValueAt(j, depth + 1));
            fcJsonWs(j);
            if (*j->p == ',') { j->p++; continue; }
            if (*j->p == '}') { j->p++; break; }
            j->bad = true;
        }
    } else if (*j->p == '[') {
        v->kind = FJ_ARR; v->items = fcListNew(j->c);
        j->p++;
        fcJsonWs(j);
        if (*j->p == ']') { j->p++; return v; }
        while (!j->bad) {
            fcListAdd(j->c, v->items, fcJsonValueAt(j, depth + 1));
            fcJsonWs(j);
            if (*j->p == ',') { j->p++; continue; }
            if (*j->p == ']') { j->p++; break; }
            j->bad = true;
        }
    } else if (*j->p == '"') { v->kind = FJ_STR; v->s = fcJsonString(j); }
    else if (strncmp(j->p, "true", 4) == 0) { v->kind = FJ_BOOL; v->b = true; j->p += 4; }
    else if (strncmp(j->p, "false", 5) == 0) { v->kind = FJ_BOOL; j->p += 5; }
    else if (strncmp(j->p, "null", 4) == 0) { v->kind = FJ_NULL; j->p += 4; }
    else { char* end; v->kind = FJ_NUM; v->n = strtod(j->p, &end); if (end == j->p) j->bad = true; v->s = fcStrN(j->c, j->p, (size_t)(end - j->p)); j->p = end; }   /* (s: the number as written) */
    return v;
}
static FcJson* fcJsonGet(const FcJson* o, const char* key) {
    int i;
    if (!o || o->kind != FJ_OBJ) return NULL;
    for (i = 0; i < o->keys->count; i++) if (fcAsciiIEq((const char*)o->keys->items[i], key)) return (FcJson*)o->items->items[i];
    return NULL;
}
static const char* fcJsonStr(const FcJson* o, const char* key) { FcJson* v = fcJsonGet(o, key); return v && v->kind == FJ_STR ? v->s : NULL; }

/* ---- the store of the installed packages ---- */
typedef struct FcPkgImport {
    const char* name;
    bool standard;
    const char* prelude;          /* relative to the package's folder, NULL: none */
    FcList* requires;             /* fc8 */
    bool notSerializable;         /* "serializable": false */
    bool hasNative;
    FcList* functions;            /* names */
    FcList* returns;              /* their "returns" (NULL: none), in the same order */
    FcList* hosts;                /* their "host" (FC_IVAL(0/1)), in the same order */
    FcList* capabilities;         /* their category of the sandbox (a name: the function's `capability`, else the package's, else "unknown"), in the same order */
    const char* dir;              /* the package's folder */
    const char* packageName;      /* the "name" of the package */
    const char* packageVersion;   /* its "version" (a project's reference to it) */
    bool overlay;                 /* the natives of a project (project/linkplan.c): no package on the disk */
    const void* overlayNative;    /* (an overlay) its natives as the manifest of a package has them (FgPkgNativeM*) */
    const char* overlayBuildDir;  /* (an overlay) InstalledPackage.BuildDirectory: <project>/out/natives-<tag> */
    const char* overlayFile;      /* (an overlay) InstalledPackage.DescriptionFile: the project file */
    FcList* drivers;              /* "drivers": the classes of the device framework it offers (fc8; NULL: none) - the warning E6004, driverwarn.c */
} FcPkgImport;

typedef struct FcStore { const char* root; FcList* imports; bool loaded; } FcStore;

static int fcCmpIgnoreCase(const void* a, const void* b) {
    const char* x = *(const char* const*)a;
    const char* y = *(const char* const*)b;
    for (;; x++, y++) {
        int cx = (unsigned char)*x, cy = (unsigned char)*y;
        if (cx >= 'a' && cx <= 'z') cx -= 32;
        if (cy >= 'a' && cy <= 'z') cy -= 32;
        if (cx != cy || !cx) return cx - cy;
    }
}

#ifndef _WIN32
#include <dirent.h>
#endif
static void fcStoreLoadCore(FcCtx* c, FcStore* store);
/* (the store is read where it lives: not into a scratch or a region that the generation of a chunk or of a library module has on - gen/staticlinkage.c) */
static void fcStoreLoad(FcCtx* c, FcStore* store) { int was = fcScratchPause(c, store); fcStoreLoadCore(c, store); fcScratchResume(c, was); }
static void fcStoreLoadCore(FcCtx* c, FcStore* store) {
    FcList* dirs = fcListNew(c);
    int i, k, f;
    store->loaded = true;
    store->imports = fcListNew(c);
    {
        /* (Windows: opendir of win32.h) */
        DIR* d;
        struct dirent* e;
        fcSeen(c, store->root);
        d = opendir(store->root);
        if (!d) return;
        while ((e = readdir(d)) != NULL) {
            if (e->d_name[0] == '.') continue;
            fcListAdd(c, dirs, (void*)fcFmt(c, "%s/%s", store->root, e->d_name));
        }
        closedir(d);
    }
    if (dirs->count > 1) qsort(dirs->items, (size_t)dirs->count, sizeof(void*), fcCmpIgnoreCase);
    for (i = 0; i < dirs->count; i++) {
        const char* dir = (const char*)dirs->items[i];
        const char* file = fcFmt(c, "%s/package.json", dir);
        size_t len = 0;
        uint8_t* text = (fcSeen(c, file), fbReadFile(file, &len));
        FcJsonReader j;
        FcJson* manifest;
        FcJson* imports;
        if (!text) continue;
        text = (uint8_t*)realloc(text, len + 1);
        text[len] = 0;
        j.c = c; j.p = (const char*)text; j.bad = false;
        if (len >= 3 && text[0] == 0xEF && text[1] == 0xBB && text[2] == 0xBF) j.p += 3;
        manifest = fcJsonValue(&j);
        free(text);
        if (j.bad || manifest->kind != FJ_OBJ) continue;
        imports = fcJsonGet(manifest, "imports");
        if (!imports || imports->kind != FJ_ARR) continue;
        for (k = 0; k < imports->items->count; k++) {
            FcJson* im = (FcJson*)imports->items->items[k];
            FcPkgImport* pi = (FcPkgImport*)fcAlloc(c, sizeof *pi);
            FcJson* v;
            pi->name = fcJsonStr(im, "name");
            if (!pi->name) continue;
            v = fcJsonGet(im, "standard"); pi->standard = v && v->kind == FJ_BOOL && v->b;
            pi->prelude = fcJsonStr(im, "prelude");
            v = fcJsonGet(im, "serializable"); pi->notSerializable = v && v->kind == FJ_BOOL && !v->b;
            pi->requires = fcListNew(c);
            v = fcJsonGet(im, "requires");
            if (v && v->kind == FJ_ARR) for (f = 0; f < v->items->count; f++) if (((FcJson*)v->items->items[f])->kind == FJ_STR) fcListAdd(c, pi->requires, (void*)((FcJson*)v->items->items[f])->s);
            pi->functions = fcListNew(c);
            pi->returns = fcListNew(c);
            pi->hosts = fcListNew(c);
            pi->capabilities = fcListNew(c);
            v = fcJsonGet(im, "drivers");
            if (v && v->kind == FJ_ARR && v->items->count > 0) {
                pi->drivers = fcListNew(c);
                for (f = 0; f < v->items->count; f++) if (((FcJson*)v->items->items[f])->kind == FJ_STR) fcListAdd(c, pi->drivers, (void*)((FcJson*)v->items->items[f])->s);
            }
            pi->packageName = fcJsonStr(manifest, "name");
            pi->packageVersion = fcJsonStr(manifest, "version");
            v = fcJsonGet(im, "native");
            if (v && v->kind == FJ_OBJ) {
                FcJson* fns = fcJsonGet(v, "functions");
                pi->hasNative = true;
                if (fns && fns->kind == FJ_ARR)
                    for (f = 0; f < fns->items->count; f++) {
                        FcJson* fn = (FcJson*)fns->items->items[f];
                        if (!fcJsonStr(fn, "name")) continue;
                        fcListAdd(c, pi->functions, (void*)fcJsonStr(fn, "name"));
                        fcListAdd(c, pi->returns, (void*)fcJsonStr(fn, "returns"));
                        { FcJson* h = fcJsonGet(fn, "host"); fcListAdd(c, pi->hosts, FC_IVAL(h && h->kind == FJ_BOOL && h->b)); }
                        { const char* cap = fcJsonStr(fn, "capability"); if (!cap) cap = fcJsonStr(v, "capability"); fcListAdd(c, pi->capabilities, (void*)(cap ? cap : "unknown")); }
                    }
            }
            pi->dir = dir;
            fcListAdd(c, store->imports, pi);
        }
    }
}
static FcPkgImport* fcStoreFindImport(FcCtx* c, FcStore* store, const char* name) {
    int i;
    if (!store->loaded) fcStoreLoad(c, store);
    for (i = 0; i < store->imports->count; i++) if (fcAsciiIEq(((FcPkgImport*)store->imports->items[i])->name, name)) return (FcPkgImport*)store->imports->items[i];
    return NULL;
}
static const char* fcAsciiLower(FcCtx* c, const char* s) {
    char* r = (char*)fcStr(c, s);
    char* q;
    for (q = r; *q; q++) if (*q >= 'A' && *q <= 'Z') *q = (char)(*q - 'A' + 'a');
    return r;
}
static const char* fcImportKey(FcCtx* c, const FcPkgImport* pi) { return fcFmt(c, "pkg:%s", fcAsciiLower(c, pi->name)); }
static FcPkgImport* fcStoreFindKey(FcCtx* c, FcStore* store, const char* key) {
    return fcStartsWith(key, "pkg:") ? fcStoreFindImport(c, store, key + 4) : NULL;
}

/* StandardPackages.Bridges */
static const char* const fcStandardBridges[] = { "graphics", "windows", "devices", "io", "filesystem", "dialogs", "ui", "linq", "reflection", "time", "random", "testing", "net",
    "process", "setup", "hash", "compression", "ai", "ai.agent", "ai.models", "assistant", "mcp", "tls", "http", "http.rpc", "http.pages", "data", "data.sqlite", "data.memory", "data.mysql",
    "data.sqlserver", "data.postgres", "http.data", "gpio", "i2c", "spi", "wifi", "audio", "usb", "tracker", "scene3d", "scene3d.terrain", "scene3d.effects", "scene3d.physics",
    "ui.docking", "ui.code", "markdown", "ui.host", "i18n", "json", "net.channel", "circuits", "circuits.ui", "console", "machine", "dos", "xms", "x86", "regex", "forge", "script", "generator", "automation", "units.electrical" };

/* ---- the width of arrays (`#arraywidth`, SPEC 8.2.3) ----
 * A setting is 0 (none), FC_ARRAY_NATIVE (as wide as `int`), 32 or 64. The width of a length is the larger one of `int` and the setting. */
enum { FC_ARRAY_NATIVE = 1, FC_ARRAY_BAD = -1 };
static int fcProcessArrayWidth;   /* `--array-width`: for every link of this process */
/* "native", "32", "64"; anything else FC_ARRAY_BAD */
static int fcArrayWidthParse(const char* text) {
    return streq0(text, "native") ? FC_ARRAY_NATIVE : streq0(text, "32") ? 32 : streq0(text, "64") ? 64 : FC_ARRAY_BAD;
}
/* before the type checker: the first one that says something - the command line, the project, the directive, the target */
static void fcSetArrayWidth(FcCtx* c, int intWidth, int project, int directive, int target) {
    int w = fcProcessArrayWidth ? fcProcessArrayWidth : project ? project : directive ? directive : target;
    c->arrayWide = w > intWidth ? w : 0;
}

/* ---- the linker ---- */
typedef struct FcLinker {
    FcCtx* c;
    FcStore store;
    FcDict nativeImports;       /* HashSet<string> */
    FcDict natives;             /* the names of the NativeRegistry */
    FcNatives registry;         /* the NativeRegistry with its indexes */
    int directiveIntWidth, directiveFloatWidth;   /* FC_NULL_INT: none */
    int directiveArrayWidth;    /* `#arraywidth` (0: none, FC_ARRAY_NATIVE, 32, 64) */
    int executionMode;          /* the mode: 0 Debug, 1 Release, 2 Performance */
    FcAsmInfo asmInfo;          /* the rest of AssemblyInfo (the subsystem, the version info, the icon) */
    bool ownSource;             /* a source of the program itself is being preprocessed: its `#import`s of packages are noted (driverwarn.c) */
    FcList* driverImports;      /* those `#import`s (FcDriverImport*, driverwarn.c; NULL: none yet) */
} FcLinker;
/* (driverwarn.c: the warning E6004) */
static void fcDriverNoteImport(FcLinker* L, const char* name);
static void fcDriverOwnSource(FcLinker* L, FcProcessed* p);
static void fcDriverCheck(FcCtx* c, FcLinker* L, FcList* processed, FcList* program, FcResolveResult* resolved, bool withFile);

/* fcParseImportName */
static const char* fcParseImportName(FcLinker* L, const char* name) {
    FcCtx* c = L->c;
    const char* lower = fcAsciiLower(c, name);
    FcPkgImport* pi;
    size_t i;
    bool bridge = false;
    if (streq0(lower, "graphics") || streq0(lower, "windows") || streq0(lower, "ui") || streq0(lower, "linq") || streq0(lower, "reflection")) return lower;
    if ((pi = fcStoreFindImport(c, &L->store, name)) != NULL) return fcImportKey(c, pi);
    for (i = 0; i < sizeof fcStandardBridges / sizeof fcStandardBridges[0]; i++) if (streq0(lower, fcStandardBridges[i])) bridge = true;
    if (bridge) fcThrow(c, FC_ERR_PRE, 0, 0, NULL, fcFmt(c, "The standard package 'fire-%s' for `#import \"%s\"` is not installed (start ember or spark once, or `ember install fire-%s`).", lower, name, lower));
    fcThrow(c, FC_ERR_PRE, 0, 0, NULL, fcFmt(c, "'%s' is not a known extension (installed packages: `ember list`, available ones: `ember find`; a library project of the solution needs a reference in the project file).", name));
}

/* fcWithDependencies */
static void fcWithDependencies(FcLinker* L, const char* importKey, FcDict* visited, FcList* out) {
    FcCtx* c = L->c;
    int i;
    if (fcStartsWith(importKey, "pkg:")) {
        FcPkgImport* pi;
        if (!fcSetAdd(visited, importKey)) return;
        if ((pi = fcStoreFindKey(c, &L->store, importKey)) != NULL)
            for (i = 0; i < pi->requires->count; i++) fcWithDependencies(L, fcParseImportName(L, (const char*)pi->requires->items[i]), visited, out);
        fcListAdd(c, out, (void*)importKey);
        return;
    }
    if (streq0(importKey, "windows")) fcListAdd(c, out, (void*)"graphics");
    /* (ui: its texts come from the package i18n - a package of the store, with what it needs) */
    if (streq0(importKey, "ui")) { fcListAdd(c, out, (void*)"graphics"); fcListAdd(c, out, (void*)"windows"); fcListAdd(c, out, (void*)"reflection"); fcWithDependencies(L, fcParseImportName(L, "i18n"), visited, out); }
    if (streq0(importKey, "linq")) fcListAdd(c, out, (void*)"reflection");
    fcListAdd(c, out, (void*)importKey);
}

/* a version as text: one to four numbers (blanks around them, a sign), the missing ones 0 (the version
 * info of Windows has four: 1.2.3 -> 1.2.3.0, as `settings.version` "1.2.3" of a package), else the version stays */
static void fcVersionSet(int* v, const char* text) {
    int n[4] = { 0, 0, 0, 0 }, k;
    const char* p = text;
    for (k = 0; k < 4; k++) {
        char* end;
        long x;
        while (*p == ' ' || (*p >= 9 && *p <= 13)) p++;
        if (!((*p >= '0' && *p <= '9') || ((*p == '-' || *p == '+') && p[1] >= '0' && p[1] <= '9'))) return;
        x = strtol(p, &end, 10);
        if (x > 2147483647L || x < -2147483647L - 1) return;
        p = end;
        while (*p == ' ' || (*p >= 9 && *p <= 13)) p++;
        n[k] = (int)x;
        if (*p == 0) break;
        if (k == 3 || *p != '.') return;
        p++;
    }
    for (k = 0; k < 4; k++) v[k] = n[k];
}
/* the directives of the version info and the icon (Linker: #name, #codename, #description, #author, #comments, #icon, #version, #fileversion) */
static void fcLinkerAsmInfo(FcAsmInfo* a, const char* name, const char* value) {
    if (streq0(name, "name")) a->productName = value;
    else if (streq0(name, "codename")) a->internalName = value;
    else if (streq0(name, "description")) a->fileDescription = value;
    else if (streq0(name, "author")) a->companyName = value;
    else if (streq0(name, "comments")) a->comments = value;
    else if (streq0(name, "icon")) a->iconPath = value;
    else if (streq0(name, "version")) fcVersionSet(a->productVersion, value);
    else if (streq0(name, "fileversion")) fcVersionSet(a->fileVersion, value);
}
/* the directives of a build with their effects */
static void fcLinkerDirective(FcCtx* c, void* state, const char* name, FcList* args, int line, FcList* importNamespaces) {
    FcLinker* L = (FcLinker*)state;
    FcToken* arg = args->count > 0 ? (FcToken*)args->items[0] : NULL;
    (void)line;
    if (streq0(name, "import")) {
        FcList* keys;
        FcPkgImport* pi;
        int i;
        if (arg->type != TT_StringLiteral) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, "Wrong arguments for the 'import' directive.");
        keys = fcListNew(c);
        fcWithDependencies(L, fcParseImportName(L, arg->stringValue), fcDictNew(c, FC_KEY_STR), keys);
        for (i = 0; i < keys->count; i++) fcSetAdd(&L->nativeImports, keys->items[i]);
        fcDriverNoteImport(L, arg->stringValue);
        /* the namespace of a package's import (the key of an import -> its namespace) */
        pi = fcStoreFindImport(c, &L->store, arg->stringValue);
        if (pi && !pi->standard && pi->prelude && pi->prelude[0] && !fcListHasStr(importNamespaces, pi->name)) fcListAdd(c, importNamespaces, (void*)pi->name);
        return;
    }
    if (streq0(name, "debug")) { L->executionMode = 0; return; }
    if (streq0(name, "performance")) { L->executionMode = 2; return; }
    if (streq0(name, "floatwidth")) {
        if (!(arg->type == TT_IntLiteral && (arg->intValue == 32 || arg->intValue == 64))) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, "The 'floatwidth' directive expects 32 or 64.");
        L->directiveFloatWidth = (int)arg->intValue;
        return;
    }
    if (streq0(name, "intwidth")) {
        if (!(arg->type == TT_IntLiteral && (arg->intValue == 16 || arg->intValue == 32 || arg->intValue == 64))) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, "The 'intwidth' directive expects 16, 32 or 64.");
        L->directiveIntWidth = (int)arg->intValue;
        return;
    }
    if (streq0(name, "arraywidth")) {
        if (arg->type == TT_IntLiteral && (arg->intValue == 32 || arg->intValue == 64)) L->directiveArrayWidth = (int)arg->intValue;
        else if (arg->type == TT_Identifier && streq0(arg->lexeme, "native")) L->directiveArrayWidth = FC_ARRAY_NATIVE;
        else fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, "The 'arraywidth' directive expects native, 32 or 64.");
        return;
    }
    if (streq0(name, "name") || streq0(name, "codename") || streq0(name, "description") || streq0(name, "author") || streq0(name, "comments") || streq0(name, "icon")
        || streq0(name, "version") || streq0(name, "fileversion")) {
        if (arg->type != TT_StringLiteral) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, fcFmt(c, "Wrong arguments for the '%s' directive.", name));
        fcLinkerAsmInfo(&L->asmInfo, name, arg->stringValue);
    }
    if (streq0(name, "noconsole")) L->asmInfo.gui = true;
}

static void fcRegisterNative(FcLinker* L, const char* name) { fcSetAdd(&L->natives, name); fcNativesRegister(L->c, &L->registry, name); }

/* the text of a file as fc8 units (File.ReadAllText) into the arena */
static bool fcReadSource(FcCtx* c, const char* path, const uint16_t** source, int* length) {
    FcU16 text = {0};
    uint16_t* copy;
    fcSeen(c, path);
    if (!fcReadText(path, &text)) return false;
    copy = (uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(text.len + 1));
    if (text.len) memcpy(copy, text.p, sizeof(uint16_t) * (size_t)text.len);
    *source = copy;
    *length = text.len;
    fcU16Free(&text);
    return true;
}

static FcProcessed* fcPreludeOf(FcLinker* L, FcPkgImport* pi, const char* key) {
    FcCtx* c = L->c;
    const char* path = fcFmt(c, "%s/%s", pi->dir, pi->prelude);
    const uint16_t* src;
    int len, arrayWidth = L->directiveArrayWidth;
    FcProcessed* p;
    if (!fcReadSource(c, path, &src, &len)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "cannot read the prelude '%s'", path));
    p = fcPreprocess(c, src, len, fcDirectoryName(c, fcFullPath(c, ".", path)));
    L->directiveArrayWidth = arrayWidth;   /* (the setting of the program counts, not one of a library) */
    p->module = key;
    p->notSerializable = pi->notSerializable;
    p->qualify = !pi->standard && pi->prelude && pi->prelude[0] ? pi->name : NULL;
    return p;
}

static FcProcessed* fcBuiltInPrelude(FcLinker* L, const char* name) {
    FcCtx* c = L->c;
    FcPkgImport* pi = fcStoreFindImport(c, &L->store, name);
    if (!pi || !pi->prelude || !pi->prelude[0])
        fcThrow(c, FC_ERR_PRE, 0, 0, NULL, fcFmt(c, "The standard package 'fire-%s' for `#import \"%s\"` is not installed (start ember or spark once, or `ember install fire-%s`).", name, name, name));
    return fcPreludeOf(L, pi, name);
}

#define FC_BRIDGE_graphics 1
#define FC_BRIDGE_windows 2
#define FC_BRIDGE_reflection 3
static void fcRegisterBridge(FcLinker* L, int which) {
#define FIRE_BRIDGE_NATIVE(import, index, name) if (which == FC_BRIDGE_##import) fcRegisterNative(L, name);
#include "../tables/bridges.def"
#undef FIRE_BRIDGE_NATIVE
}

/* The preludes of the imports go in behind the standard prelude (each insertion before the earlier ones); the number inserted */
static int fcInsertPreludes(FcLinker* L, FcList* processed) {
    FcCtx* c = L->c;
    int inserted = 0, i;
    FcList* keys = fcListNew(c);
    if (fcDictHas(&L->nativeImports, "graphics")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "graphics")); inserted++; fcRegisterBridge(L, FC_BRIDGE_graphics); }
    if (fcDictHas(&L->nativeImports, "windows")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "windows")); inserted++; fcRegisterBridge(L, FC_BRIDGE_windows); }
    if (fcDictHas(&L->nativeImports, "ui")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "ui")); inserted++; }
    if (fcDictHas(&L->nativeImports, "linq")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "linq")); inserted++; }
    if (fcDictHas(&L->nativeImports, "reflection")) { fcListInsert(c, processed, 1, fcBuiltInPrelude(L, "reflection")); inserted++; fcRegisterBridge(L, FC_BRIDGE_reflection); }
    FC_DICT_EACH(&L->nativeImports, e) if (fcStartsWith((const char*)e->key, "pkg:")) fcListAdd(c, keys, (void*)e->key);
    if (keys->count > 1) qsort(keys->items, (size_t)keys->count, sizeof(void*), fcCmpOrdinal);
    for (i = 0; i < keys->count; i++) {
        const char* key = (const char*)keys->items[i];
        FcPkgImport* pi = fcStoreFindKey(c, &L->store, key);
        int f;
        if (!pi) fcThrow(c, FC_ERR_LINKER, 1, 0, NULL, fcFmt(c, "The import '%s' belongs to a package that is not installed.", key + 4));
        if (pi->prelude && pi->prelude[0]) { fcListInsert(c, processed, 1, fcPreludeOf(L, pi, key)); inserted++; }
        for (f = 0; f < pi->functions->count; f++) fcRegisterNative(L, (const char*)pi->functions->items[f]);
    }
    return inserted;
}

/* fcNativeReturnTypes */
static FcDict* fcNativeReturnTypes(FcLinker* L) {
    FcCtx* c = L->c;
    FcDict* types = fcDictNew(c, FC_KEY_STR);
    int f;
    FC_DICT_EACH(&L->nativeImports, e) {
        FcPkgImport* pi;
        if (!fcStartsWith((const char*)e->key, "pkg:") || !(pi = fcStoreFindKey(c, &L->store, (const char*)e->key)) || !pi->hasNative) continue;
        for (f = 0; f < pi->functions->count; f++) {
            const char* ret = (const char*)pi->returns->items[f];
            const char* t;
            const char* end;
            if (!ret) continue;
            for (t = ret; *t == ' ' || *t == '\t'; t++) {}
            if (!*t) continue;
            end = t + strlen(t);
            while (end > t && (end[-1] == ' ' || end[-1] == '\t')) end--;
            fcDictAdd(types, pi->functions->items[f], (void*)fcStrN(c, t, (size_t)(end - t)));
        }
    }
    return types;
}

/* the result of the frontend: the program as the type checker left it */
typedef struct FcFrontend { FcList* program; FcResolveResult* resolved; int firstUserSource; FcList* processed; FcLinker* linker; const uint16_t* userText; int userLength; } FcFrontend;

static void fcTypeCheckRun(FcCtx* c, FcList* program, FcResolveResult* resolved, bool strict, int firstUserSource, int reportFrom, int intWidth, int floatWidth, FcDict* nativeReturns);

/* E6003, the link check (typechecker1.c LinkMiss): the sources of a module use a member of a class of another module that this version of that module does not
 * have - a package of the store older than the library that uses it, or the other way round. The program would fail at run time (MissingMemberException), so the
 * build fails here, whatever the mode; one error for each module, class and member (the first use). The errors of the type check come first (when there are
 * any, they were thrown already). */
static const char* nsStaleNote(FcCtx* c, const char* storeRoot, const char* packageName);   /* (project/standard.c) */
static bool fcModuleIsPackage(const char* key) { return fcStartsWith(key, "pkg:") || streq0(key, "graphics") || streq0(key, "windows") || streq0(key, "ui") || streq0(key, "linq") || streq0(key, "reflection"); }
/* the name of a module for a message: the import of a package as the package spells it (`pkg:circuits.ui`: circuits.ui), a library of the project by its import name */
static const char* fcModuleName(FcCtx* c, FcStore* store, const char* key) {
    FcPkgImport* pi;
    if (!fcModuleIsPackage(key)) return key;
    pi = fcStoreFindImport(c, store, fcStartsWith(key, "pkg:") ? key + 4 : key);
    return pi ? pi->name : fcStartsWith(key, "pkg:") ? key + 4 : key;
}
static void fcCheckLinks(FcCtx* c, FcResolveResult* resolved, FcStore* store) {
    FcList* errors;
    int i;
    if (!resolved->linkProblems || resolved->linkProblems->count == 0) return;
    errors = fcListNew(c);
    for (i = 0; i < resolved->linkProblems->count; i++) {
        const FcLinkProblem* p = (const FcLinkProblem*)resolved->linkProblems->items[i];
        const char* user = fcModuleName(c, store, p->userModule);
        const char* decl = fcModuleName(c, store, p->declModule);
        const char* cls = p->cls;
        const char* text;
        const char* hint;
        const char* file = NULL;
        FcProcessed* src = c->lineSources && p->source >= 0 && p->source < c->lineSourceTotal ? c->lineSources[p->source] : NULL;
        switch (p->what) {
            case LW_Read: text = fcFmt(c, "uses the field or property '%s' of '%s' (module %s), which this version of %s does not have", p->member, cls, decl, decl); break;
            case LW_Write: text = fcFmt(c, "assigns the field or property '%s' of '%s' (module %s), which this version of %s does not have", p->member, cls, decl, decl); break;
            case LW_Method: text = fcFmt(c, "calls the method '%s' of '%s' (module %s), which this version of %s does not have", p->member, cls, decl, decl); break;
            case LW_Arity: text = fcFmt(c, "calls the method '%s' of '%s' (module %s) with %d argument(s), but this version of %s takes %s", p->member, cls, decl, p->argc, decl, p->takes); break;
            default: text = fcFmt(c, "creates '%s' (module %s) with %d argument(s), but this version of %s takes %s", cls, decl, p->argc, decl, p->takes); break;
        }
        if (streq0(p->declModule, "core"))
            hint = "this forge is probably older than the source that uses it: use the forge of the same checkout";
        else if (fcModuleIsPackage(p->declModule)) {
            FcPkgImport* pi = fcStoreFindImport(c, store, decl);
            const char* note = pi && pi->packageName ? nsStaleNote(c, store->root, pi->packageName) : NULL;
            hint = fcFmt(c, "the installed package is probably older than the source it was built against: run %s%s%s",
                pi && !pi->standard ? "'forge install <folder>' with the current package" : "'forge install-standard' (or 'forge install <folder>')", note ? " - " : "", note ? note : "");
        } else
            hint = fcFmt(c, "'%s' and the library project '%s' do not fit each other: change the one or the other", user, decl);
        if (src && src->name) file = src->name;
        else file = user;
        fcListAdd(c, errors, fcDiagAt(c, p->source, p->line, fcFmt(c, "'%s' %s - %s", user, text, hint), FC_SEV_ERROR, "E6003", file, 0));
    }
    {
        FcDiagnostic* first = (FcDiagnostic*)errors->items[0];
        c->err.kind = FC_ERR_TYPECHECK;
        c->err.message = first->message;
        c->err.line = first->line;
        c->err.column = 0;
        c->err.file = NULL;
        c->err.source = -1;
        c->err.list = errors;
        fcRethrow(c);
    }
}

/* One file up to and with the type check */
static FcFrontend* fcCompileFrontend(FcCtx* c, const char* path, const char* preludePath, const char* storeRoot, bool strict) {
    FcLinker* L = (FcLinker*)fcAlloc(c, sizeof *L);
    FcList* processed = fcListNew(c);
    FcFrontend* fe = (FcFrontend*)fcAlloc(c, sizeof *fe);
    const uint16_t* src;
    int len, firstUserSource = 1;
    const char* full = fcFullPath(c, ".", path);
    const char* folder = fcDirectoryName(c, full);
    FcProcessed* p;
    FcProcessed** arr;
    int i, intWidth, floatWidth;
    L->c = c;
    L->store.root = storeRoot;
    L->directiveIntWidth = L->directiveFloatWidth = FC_NULL_INT;
    L->directiveArrayWidth = 0;
    fcDictInit(c, &L->nativeImports, FC_KEY_STR);
    fcDictInit(c, &L->natives, FC_KEY_STR);
    fcNativesInit(c, &L->registry);
    L->executionMode = 1;
    /* ("print" and the base natives: natives.def) */
#define FIRE_NATIVE(index, name) fcRegisterNative(L, name);
#include "../tables/natives.def"
#undef FIRE_NATIVE
    fcSetAdd(&L->nativeImports, "print");
    fcSymbolsForHost(c, c->symbols);
    c->sharedIncluded = fcListNew(c);
    fcListAdd(c, c->sharedIncluded, (void*)full);
    c->resourcePaths = fcListNew(c);
    c->resourceNames = fcListNew(c);
    c->directiveHook = fcLinkerDirective;
    c->directiveState = L;
    if (!fcReadSource(c, preludePath, &src, &len)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "cannot read the prelude '%s'", preludePath));
    fcListAdd(c, processed, fcPreprocess(c, src, len, folder));
    if (!fcReadSource(c, full, &src, &len)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "cannot read '%s'", path));
    fe->userText = src;
    fe->userLength = len;
    fe->linker = L;
    L->ownSource = true;
    p = fcPreprocess(c, src, len, folder);
    L->ownSource = false;
    fcDriverOwnSource(L, p);
    p->name = fcStr(c, fcBaseName(path));
    fcListAdd(c, processed, p);
    firstUserSource += fcInsertPreludes(L, processed);
    c->directiveHook = NULL;
    { char step[64]; snprintf(step, sizeof step, "Compiling fire: parsing %d sources", processed->count); fcMonitorStep(0, step, 0, 4); }   /* (for a build that reports) */
    arr = (FcProcessed**)fcAlloc(c, sizeof(FcProcessed*) * (size_t)processed->count);
    for (i = 0; i < processed->count; i++) arr[i] = (FcProcessed*)processed->items[i];
    c->wideElems = L->directiveIntWidth != FC_NULL_INT && L->directiveIntWidth < 64;
    fe->program = fcParseMultiple(c, arr, processed->count);
    if (c->testDriver) fcTestDriverApply(c, fe->program, processed, firstUserSource);   /* (`forge test`) */
    fcMonitorStep(0, "Compiling fire: resolving names", 1, 4);
    fe->resolved = fcResolve(c, fe->program, &L->natives);
    fe->firstUserSource = firstUserSource;
    fe->processed = processed;
    intWidth = L->directiveIntWidth != FC_NULL_INT ? L->directiveIntWidth : 64;
    floatWidth = L->directiveFloatWidth != FC_NULL_INT ? L->directiveFloatWidth : 64;
    fcSetArrayWidth(c, intWidth, 0, L->directiveArrayWidth, 0);
    fcMonitorStep(0, "Compiling fire: checking types", 2, 4);
    fcTypeCheckRun(c, fe->program, fe->resolved, strict, firstUserSource, firstUserSource, intWidth, floatWidth, fcNativeReturnTypes(L));
    fcCheckLinks(c, fe->resolved, &L->store);
    fcDriverCheck(c, L, processed, fe->program, fe->resolved, false);
    return fe;
}

/* ---- the rest of the link: the bytecode compiler and the linked program ---- */

/* A program with narrow floats: the constants of every chunk once, narrowed */
typedef FcConst* (*FcNarrow)(FcCtx* c, const FcConst* v, int bits);
static FcConst* fcNarrowFloat(FcCtx* c, const FcConst* v, int bits) {
    FcConst* k;
    (void)bits;
    if (v->kind != CK_Float) return NULL;
    k = (FcConst*)fcAlloc(c, sizeof *k); *k = *v;
    k->f = (double)(float)v->f;
    return k;
}
static int64_t fcCutInt(int64_t v, int bits) { return bits == 16 ? (int64_t)(int16_t)v : (int64_t)(int32_t)v; }
/* A whole number that the program's `int` does not hold keeps its 64 bits (SPEC 8.2.2: a constant is never cut); a value of an enum has them anyway (EnumV). */
static FcConst* fcNarrowInt(FcCtx* c, const FcConst* v, int bits) {
    if (!(v->kind == CK_Int && v->wide == 0 && v->en == NULL && fcCutInt(v->i, bits) != v->i)) return NULL;
    return fcConstWithWide(c, v, 64);
}
typedef struct FcNarrowing { FcCtx* c; FcDict* seen; FcNarrow narrow; int bits; } FcNarrowing;
static void fcNarrowChunk(FcNarrowing* n, FcChunk* chunk);
static void fcNarrowProto(FcNarrowing* n, FcProto* proto) {
    int i;
    if (!proto || !fcSetAdd(n->seen, proto->chunk)) return;
    fcNarrowChunk(n, proto->chunk);
    for (i = 0; i < proto->paramDefaults->count; i++) fcNarrowProto(n, (FcProto*)proto->paramDefaults->items[i]);
}
static void fcNarrowChunk(FcNarrowing* n, FcChunk* chunk) {
    int i;
    for (i = 0; i < chunk->constants->count; i++) {
        FcConst* narrowed = n->narrow(n->c, (FcConst*)chunk->constants->items[i], n->bits);
        if (narrowed) chunk->constants->items[i] = narrowed;
    }
    for (i = 0; i < chunk->functions->count; i++) fcNarrowProto(n, (FcProto*)chunk->functions->items[i]);
}
static void fcNarrow(FcCtx* c, FcCompiled* program, FcNarrow narrow, int bits) {
    FcNarrowing n;
    int i;
    n.c = c; n.seen = fcDictNew(c, FC_KEY_PTR); n.narrow = narrow; n.bits = bits;
    if (fcSetAdd(n.seen, program->topLevel)) fcNarrowChunk(&n, program->topLevel);
    FC_DICT_EACH(program->classes, e) {
        FcRtClass* rc = (FcRtClass*)e->value;
        for (i = 0; i < rc->fieldInits->count; i++) fcNarrowProto(&n, (FcProto*)rc->fieldInits->items[i]);
        for (i = 0; i < rc->staticFieldInits->count; i++) fcNarrowProto(&n, (FcProto*)rc->staticFieldInits->items[i]);
        FC_DICT_EACH(rc->methods, m) { FcList* overloads = (FcList*)m->value; int k; for (k = 0; k < overloads->count; k++) fcNarrowProto(&n, (FcProto*)overloads->items[k]); }
        for (i = 0; i < rc->ctorProtos->count; i++) fcNarrowProto(&n, (FcProto*)rc->ctorProtos->items[i]);
        for (i = 0; i < rc->extraConstructors->count; i++) fcNarrowProto(&n, (FcProto*)rc->extraConstructors->items[i]);
        fcNarrowProto(&n, rc->destructor);
    }
}

/* nlSafe */
static const char* fcPkgSafe(FcCtx* c, const char* text) {
    FcBuf b = {0};
    const unsigned char* p = (const unsigned char*)text;
    fcBufStr(&b, "");
    while (*p) {
        uint16_t u = fc8Next(&p);
        if (fcIsLetterOrDigit(u)) { if (u < 0x80) fcBufChar(&b, (char)tolower(u)); else fcBufUnit(&b, u); }
        else fcBufChar(&b, '_');
    }
    return fcBufDone(c, &b);
}
#ifdef _WIN32
#define FC_LIB_PREFIX ""
#define FC_LIB_EXT ".dll"
#elif defined(__APPLE__)
#define FC_LIB_PREFIX "lib"
#define FC_LIB_EXT ".dylib"
#else
#define FC_LIB_PREFIX "lib"
#define FC_LIB_EXT ".so"
#endif
/* the natives of a package's import */
static void fcPackageNativesOf(FcLinker* L, FcList** names, FcList** libraries, FcList** capabilities) {
    FcCtx* c = L->c;
    FcList* keys = fcListNew(c);
    int i, f;
    *names = fcListNew(c);
    *libraries = fcListNew(c);
    *capabilities = fcListNew(c);
    FC_DICT_EACH(&L->nativeImports, e) if (fcStartsWith((const char*)e->key, "pkg:")) fcListAdd(c, keys, (void*)e->key);
    if (keys->count > 1) qsort(keys->items, (size_t)keys->count, sizeof(void*), fcCmpOrdinal);
    for (i = 0; i < keys->count; i++) {
        FcPkgImport* pi = fcStoreFindKey(c, &L->store, (const char*)keys->items[i]);
        if (!pi || !pi->hasNative) continue;
        for (f = 0; f < pi->functions->count; f++) {
            const char* name = (const char*)pi->functions->items[f];
            if (fcListHasStr(*names, name)) continue;
            fcListAdd(c, *names, (void*)name);
            fcListAdd(c, *capabilities, pi->capabilities && f < pi->capabilities->count ? pi->capabilities->items[f] : (void*)"unknown");
            if (FC_VALI(pi->hosts->items[f])) fcListAdd(c, *libraries, (void*)"@host");
            else fcListAdd(c, *libraries, (void*)fcFmt(c, FC_LIB_PREFIX "fire_pkg_%s_%s" FC_LIB_EXT, fcPkgSafe(c, pi->packageName ? pi->packageName : ""), fcPkgSafe(c, pi->name)));
        }
    }
}

/* The link of one file (as `forge bytecode <file> [-m <mode>]`): the linked program. modeOverride: -1 none */
/* ---- stack traces (docs/spec/STACKTRACE.md section 7) ---- */
/* `--stacktrace` : -1 none, else STM_* */
static int fcProcessStackTrace = -1;
/* `--types` of the command line (process-wide, like --stacktrace): -1 none, 0 lax, 1 strict. Besides the compiler it is the default of the markup binding mode (docs/ui/markup.md "Converters: lax and strict") */
static int fcProcessTypes = -1;
/* StackTraceModes.Parse: the name trimmed, any case - STM_*, -1: none */
static int fcStackTraceParse(const char* text) {
    char low[16];
    size_t k = 0, n;
    if (!text) return -1;
    while (*text == ' ' || *text == '\t' || *text == '\n' || *text == '\r') text++;
    n = strlen(text);
    while (n > 0 && (text[n - 1] == ' ' || text[n - 1] == '\t' || text[n - 1] == '\n' || text[n - 1] == '\r')) n--;
    if (n >= sizeof low) return -1;
    for (k = 0; k < n; k++) low[k] = (char)(text[k] >= 'A' && text[k] <= 'Z' ? text[k] - 'A' + 'a' : text[k]);
    low[n] = 0;
    return streq(low, "off") ? STM_Off : streq(low, "calls") ? STM_Calls : streq(low, "lines") ? STM_Lines : -1;
}
/* Path.GetFileName */
static const char* fcTraceFileName(const char* path) {
    const char* slash = strrchr(path, '/');
#ifdef _WIN32
    const char* back = strrchr(path, '\\');
    if (back && (!slash || back > slash)) slash = back;
#endif
    return slash ? slash + 1 : path;
}
/* Path.GetRelativePath(dir, file) with `/` (both full paths): `..` for each part of the folder behind the parts both share, then the rest of the file */
static void fcTraceSplit(FcCtx* c, const char* path, FcList* parts) {
    const char* p = path;
    while (*p) {
        const char* e = p;
        char* part;
#ifdef _WIN32
        while (*e && *e != '/' && *e != '\\') e++;
#else
        while (*e && *e != '/') e++;
#endif
        if (e > p || p == path) { part = (char*)fcAlloc(c, (size_t)(e - p) + 1); memcpy(part, p, (size_t)(e - p)); part[e - p] = 0; fcListAdd(c, parts, part); }
        p = *e ? e + 1 : e;
    }
}
static const char* fcTraceRelative(FcCtx* c, const char* dir, const char* file) {
    FcList* d = fcListNew(c);
    FcList* f = fcListNew(c);
    FcBuf b = {0};
    char* out;
    int common = 0, i;
    fcTraceSplit(c, dir, d);
    fcTraceSplit(c, file, f);
    while (common < d->count && common < f->count && streq((const char*)d->items[common], (const char*)f->items[common])) common++;
    for (i = common; i < d->count; i++) fcBufStr(&b, i + 1 < d->count || common < f->count ? "../" : "..");
    for (i = common; i < f->count; i++) { fcBufStr(&b, (const char*)f->items[i]); if (i + 1 < f->count) fcBufStr(&b, "/"); }
    if (b.len == 0) return ".";
    out = (char*)fcAlloc(c, b.len + 1);
    memcpy(out, b.p, b.len);
    out[b.len] = 0;
    fcBufFree(&b);
    return out;
}
/* The files `#include`d into the sources (FcCtx.lineIncluded, preprocessor.c FcLineMap) are sources of their own after the program's: the line tables name
 * them (bytecode.c fcChunkMarkLine), so a trace, the debugger and `#line` of a native build show their file and line. Their paths after the program's
 * sources (SourceFilesOf; SourceHashesOf: none - the debugger compares the hashes with the texts the program was built from, the sources) - before
 * fcLinkTrace, which names them like the source they are included into. */
static void fcLinkIncludedFiles(FcCtx* c, FcLinked* linked) {
    int i;
    if (!c->lineIncluded || c->lineIncluded->count == 0 || !linked->sourceFiles) return;
    while (linked->sourceFiles->count < c->lineSourceCount) fcListAdd(c, linked->sourceFiles, NULL);
    while (linked->sourceHashes && linked->sourceHashes->count < c->lineSourceCount) fcListAdd(c, linked->sourceHashes, NULL);
    for (i = 0; i < c->lineIncluded->count; i++) {
        const FcIncludedFile* f = (const FcIncludedFile*)c->lineIncluded->items[i];
        fcListAdd(c, linked->sourceFiles, (void*)f->path);
        if (linked->sourceHashes) fcListAdd(c, linked->sourceHashes, NULL);   /* (no hash: spark compares the texts it built from - the program's sources) */
    }
}
/* (the module of an included file is that of the source it is included into) */
static void fcLinkIncludedModules(FcCtx* c, FcList* modules) {
    int i;
    if (!c->lineIncluded || c->lineIncluded->count == 0 || !modules) return;
    while (modules->count < c->lineSourceCount) fcListAdd(c, modules, NULL);
    for (i = 0; i < c->lineIncluded->count; i++) {
        int includer = ((const FcIncludedFile*)c->lineIncluded->items[i])->includer;
        fcListAdd(c, modules, includer >= 0 && includer < modules->count ? modules->items[includer] : NULL);
    }
}

/* ---- the native stack guard (docs/spec/STACKTRACE.md section 14, docs/spec/NATIVE_BACKEND.md): the check of the stack pointer at the entry of every fire
 * function of a native build that turns running out of stack into the StackOverflowException. `--stack-guard on|off|auto` (process-wide), the project's
 * "stackGuard"; without either `auto`. Without the guard a stack overflow is a crash (the last-resort handler: "Fatal error: Stack overflow ...", exit
 * code 70). The VM counts its frames whatever this says. ---- */
enum { FC_GUARD_OFF = 0, FC_GUARD_ON = 1, FC_GUARD_AUTO = 2 };
/* THE rule of `auto` - the one place that decides it (flip it here): off in Performance mode, on in Debug and Release. */
static bool fcStackGuardAuto(int mode) { return mode != 2; }
/* `--stack-guard` (process-wide): -1 none, else FC_GUARD_* */
static int fcProcessStackGuard = -1;
/* "on", "off", "auto" (trimmed, any case) - FC_GUARD_*, -1: none of them */
static int fcStackGuardParse(const char* text) {
    char low[16];
    size_t k, n;
    if (!text) return -1;
    while (*text == ' ' || *text == '\t') text++;
    n = strlen(text);
    while (n > 0 && (text[n - 1] == ' ' || text[n - 1] == '\t')) n--;
    if (n >= sizeof low) return -1;
    for (k = 0; k < n; k++) low[k] = (char)(text[k] >= 'A' && text[k] <= 'Z' ? text[k] - 'A' + 'a' : text[k]);
    low[n] = 0;
    return streq(low, "off") ? FC_GUARD_OFF : streq(low, "on") ? FC_GUARD_ON : streq(low, "auto") ? FC_GUARD_AUTO : -1;
}
/* FcLinked.noStackGuard (after linked->mode): the command line, else the project's setting, else auto. */
static void fcLinkStackGuard(FcLinked* linked, const char* projectSetting) {
    int setting = fcProcessStackGuard >= 0 ? fcProcessStackGuard : fcStackGuardParse(projectSetting);
    bool on = setting == FC_GUARD_ON || (setting != FC_GUARD_OFF && fcStackGuardAuto(linked->mode));
    linked->noStackGuard = on ? 0 : 1;
}

/* ---- the memory reserve (docs/spec/STACKTRACE.md section 14): the bytes a native program holds for the OutOfMemoryException. `--memory-reserve <size>`
 * (process-wide), the project's "memoryReserve"; without either what the target has (FgTarget.memoryReserve; a PC: 1 MB, FIRE_OOM_RESERVE in fire_rt.h). ---- */
enum { FC_RESERVE_AUTO = -1, FC_RESERVE_BAD = -2, FC_RESERVE_UNSET = -3 };
/* `--memory-reserve` (process-wide): FC_RESERVE_UNSET not given, FC_RESERVE_AUTO, else bytes */
static int fcProcessMemoryReserve = -3;
/* "auto", "none", a number of bytes or one with a unit ("4096", "4 KB", "1M"; any case, trimmed): the bytes, FC_RESERVE_AUTO, FC_RESERVE_BAD (not a size,
 * or more than 1 GB) */
static int fcMemoryReserveParse(const char* text) {
    char low[24];
    double n = 0;
    size_t k = 0;
    if (!text) return FC_RESERVE_AUTO;
    for (; *text; text++) {
        char ch = *text;
        if (ch == ' ' || ch == '\t') continue;
        if (k + 1 >= sizeof low) return FC_RESERVE_BAD;
        low[k++] = (char)(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
    }
    low[k] = 0;
    if (streq(low, "auto")) return FC_RESERVE_AUTO;
    if (streq(low, "none")) return 0;
    for (k = 0; low[k] >= '0' && low[k] <= '9'; k++) n = n * 10 + (low[k] - '0');
    if (k == 0) return FC_RESERVE_BAD;
    if (streq(low + k, "k") || streq(low + k, "kb")) n *= 1024;
    else if (streq(low + k, "m") || streq(low + k, "mb")) n *= 1024 * 1024;
    else if (low[k] && !streq(low + k, "b")) return FC_RESERVE_BAD;
    return n <= 1024.0 * 1024 * 1024 ? (int)n : FC_RESERVE_BAD;
}
/* FcLinked.memoryReserve: the command line, else the project's setting, else the target's. */
static void fcLinkMemoryReserve(FcLinked* linked, const char* projectSetting) {
    int bytes = fcProcessMemoryReserve != FC_RESERVE_UNSET ? fcProcessMemoryReserve : fcMemoryReserveParse(projectSetting);
    linked->memoryReserve = bytes >= 0 ? 1 + bytes : 0;
}

/* What a trace has and the names of the files in it: Debug always lines; the command line, the last `#stacktrace` of the program, the project, the mode's default
 * (Performance off, else lines) - StackTraceModes.Effective; the names of the sources (the program's `userCount` from `firstUser`). */
static void fcLinkTrace(FcCtx* c, FcLinked* linked, const FcList* program, const FcList* processed, const char* projectSetting, int configured, int firstUser, int userCount) {
    int source = -1, project = fcStackTraceParse(projectSetting), i;
    FcList* files = linked->sourceFiles;
    const char* baseDir = NULL;
    for (i = 0; program && i < program->count; i++)
        if (((const FcStmt*)program->items[i])->kind == SK_StackTraceDirective) source = (int)((const FcStackTraceDirective*)program->items[i])->mode;
    linked->stackTrace = linked->mode == 0 ? STM_Lines : fcProcessStackTrace >= 0 ? fcProcessStackTrace : source >= 0 ? source : project >= 0 ? project : configured >= 0 ? configured
        : linked->mode == 2 ? STM_Off : STM_Lines;
    linked->traceFiles = fcListNew(c);
    if (!files) return;
    if (firstUser >= 0 && firstUser < files->count && files->items[firstUser]) {
        const char* first = (const char*)files->items[firstUser];
        const char* name = fcTraceFileName(first);
        size_t n = (size_t)(name - first);
        char* d = (char*)fcAlloc(c, n + 1);
        memcpy(d, first, n);
        d[n] = 0;
        while (n > 1 && d[n - 1] == '/') d[--n] = 0;   /* (Path.GetDirectoryName: without the separator) */
        baseDir = d;
    }
    for (i = 0; i < files->count; i++) {
        const char* file = (const char*)files->items[i];
        const char* name = NULL;
        int at = i;   /* (an included file: named as the source it is in - a file of the program relative, of a library with its module) */
        if (c->lineIncluded && i >= c->lineSourceCount && i - c->lineSourceCount < c->lineIncluded->count)
            at = ((const FcIncludedFile*)c->lineIncluded->items[i - c->lineSourceCount])->includer;
        if (at != i) {
            if (at >= firstUser && at < firstUser + userCount) name = baseDir ? fcTraceRelative(c, baseDir, file) : fcTraceFileName(file);
            else if (at >= 0 && at < firstUser) {
                const char* module = processed && at < processed->count ? ((const FcProcessed*)processed->items[at])->module : NULL;
                name = module ? fcFmt(c, "%s:%s", module, fcTraceFileName(file)) : fcTraceFileName(file);
            }
        } else if (i >= firstUser && i < firstUser + userCount)
            name = !file ? fcFmt(c, "fire:source/%d", i - firstUser) : baseDir ? fcTraceRelative(c, baseDir, file) : fcTraceFileName(file);
        else if (file && i < firstUser) {   /* (a library: its module before its file name - `lib:util.fire`) */
            const char* module = processed && i < processed->count ? ((const FcProcessed*)processed->items[i])->module : NULL;
            name = module ? fcFmt(c, "%s:%s", module, fcTraceFileName(file)) : fcTraceFileName(file);
        }
        fcListAdd(c, linked->traceFiles, (void*)name);
    }
}

static FcLinked* fcLinkFileFe(FcCtx* c, const char* path, const char* preludePath, const char* storeRoot, bool strict, int modeOverride, FcFrontend** frontend);
static FcLinked* fcLinkFile(FcCtx* c, const char* path, const char* preludePath, const char* storeRoot, bool strict, int modeOverride) {
    return fcLinkFileFe(c, path, preludePath, storeRoot, strict, modeOverride, NULL);
}
/* (frontend: gets the frontend of the link - its store and its natives, for the engine vm of build/cvm.c) */
static FcLinked* fcLinkFileFe(FcCtx* c, const char* path, const char* preludePath, const char* storeRoot, bool strict, int modeOverride, FcFrontend** frontend) {
    FcFrontend* fe = fcCompileFrontend(c, path, preludePath, storeRoot, strict);
    FcLinker* L = fe->linker;
    FcCompiled* compiled = (fcMonitorStep(0, "Compiling fire: generating bytecode", 3, 4), fcCompile(c, fe->program, fe->resolved, &L->registry, false));
    FcLinked* linked = (FcLinked*)fcAlloc(c, sizeof *linked);
    FcDict* notSerializable = fcDictNew(c, FC_KEY_STR);
    int i, user, total = fe->processed->count;
    for (i = 0; i < fe->processed->count; i++) if (((FcProcessed*)fe->processed->items[i])->notSerializable) fcSetAdd(notSerializable, fcFmt(c, "%d", i));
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
    linked->program = compiled;
    linked->floatWidth = L->directiveFloatWidth != FC_NULL_INT ? L->directiveFloatWidth : 64;
    if (linked->floatWidth == 32) fcNarrow(c, compiled, fcNarrowFloat, 32);
    linked->intWidth = L->directiveIntWidth != FC_NULL_INT ? L->directiveIntWidth : 64;
    if (linked->intWidth < 64) fcNarrow(c, compiled, fcNarrowInt, linked->intWidth);
    linked->wordWidth = 64;
    linked->arrayWide = c->arrayWide;
    linked->firstUserSource = fe->firstUserSource;
    linked->mode = modeOverride >= 0 ? modeOverride : L->executionMode;
    linked->asmInfo = &L->asmInfo;
    linked->nativeImports = &L->nativeImports;
    fcPackageNativesOf(L, &linked->packageNatives, &linked->packageNativeLibraries, &linked->packageNativeCapabilities);
    linked->graphicsNatives = NULL;
    /* SourceFilesOf / SourceHashesOf: the user's file is the last source (`forge test`: before the driver, "<tests>") */
    linked->sourceFiles = fcListNew(c);
    linked->sourceHashes = fcListNew(c);
    for (i = 0; i < total; i++) { fcListAdd(c, linked->sourceFiles, NULL); fcListAdd(c, linked->sourceHashes, NULL); }
    user = c->testDriver && total >= 2 ? total - 2 : total - 1;
    if (user >= 0) {
        linked->sourceFiles->items[user] = (void*)fcFullPath(c, ".", path);
        linked->sourceHashes->items[user] = (void*)fcSha256OfText(c, fc8FromU16(c, fe->userText, fe->userLength));
    }
    fcLinkIncludedFiles(c, linked);
    fcLinkTrace(c, linked, fe->program, NULL, NULL, -1, user, 1);
    /* ("core", then the module of each source - a plugin's bytecode, build/plugin.c) */
    linked->sourceModules = fcListNew(c);
    for (i = 0; i < fe->processed->count; i++) fcListAdd(c, linked->sourceModules, i == 0 ? (void*)"core" : (void*)((FcProcessed*)fe->processed->items[i])->module);
    fcLinkIncludedModules(c, linked->sourceModules);
    if (frontend) *frontend = fe;
    return linked;
}
