/* native/forge/tools/automation.c - the scripts that build and publish a project (docs/tools/automation.md, docs/spec/AUTOMATION.md): when one runs, its program (compiled
 * once, in the cache of the user), its frame (docs/spec/SANDBOX.md "The frame"), its process, and what it asks forge to do.
 *
 * A script is a program of its own in the VM. forge does the work: each call of the package `automation` is one line of JSON behind a mark on the stdout of the script,
 * the answer one line on its stdin; everything else it writes is log. So the unsaved texts of an editor, the report, cancelling and the caches are those of every build.
 *
 * What a script lets forge do is held to the frame of the script (auPathProblem): forge would be the way around it. While forge looks at a path and uses it, the script
 * is stopped - another thread of it could put a link there in between.
 *
 * The order: build.fire of the referenced projects (once in a run), then the one of the project; publish.fire at a publish. Build() of a script on its own project is the
 * build forge has, any other project is built by its own script. */

/* what a build is asked for (NULL: as the project says) */
typedef struct AuAsk { const char* target; const char* mode; const char* engine; const char* toolchain; const char* output; FcList* defines; bool rebuild; FcList* folders; int clean /* -1 */; FcList* resources /* autoresources.c */; } AuAsk;
/* what one made: Automation.BuildResult, PublishResult */
typedef struct AuBuilt {
    PjLoaded* project; const char* target; const char* arch; const char* mode; const char* program; const char* folder; const char* version; bool upToDate; int warnings; long long ms;
    bool published; FcList* folders; FcList* files;
} AuBuilt;
/* a script that runs */
typedef struct AuCall {
    struct AuCall* up;
    AuOwner* owner; bool publish; bool asRef;
    AuAsk ask;
    const char* script;            /* relative to the solution */
    const char* entry;
    const char* mark; const char* temp;
    FcList* results;               /* AuBuilt* of its own project */
    const char* failure; const char* lastError; int errorLine; bool quiet;   /* (of an exception nobody caught: where in the script) */
    const char* base;              /* the folder of the step: where its relative targets lie (NULL: not asked for yet) */
    FcList* folders;               /* of a publish */
    FcDict* listed;                /* the files forge named to it (`Files`): they may be copied, wherever they lie */
    FcList* secrets;
    int copied; bool publishedHere;
    bool ended, stopped; int code;
#ifdef _WIN32
    HANDLE job, process, in, out, err;
#else
    pid_t pid; int in, out, err;
#endif
} AuCall;

static struct AuState {
    bool on;                       /* this command runs scripts */
    bool ready;                    /* the workspace is open, the question is answered */
    FcCtx* c; const TcOptions* o; const char* prelude; const char* storeRoot; PjOut* po; PjWorkspace* w;
    AuConsent* consent;
    AuAsk ask;                     /* of the command line */
    PjLoaded* selected;            /* the project of `run`, `test`, `bytecode` */
    AuCall* top;
    FcDict* done;                  /* what was built by a script in this run: project and options -> FcList* of AuBuilt */
    PjPublishRun* run; bool publishing; const PjPublishOptions* publishOptions;
    PjLoaded* skipPublish;         /* its publish.fire asked for the publish of forge itself */
    bool bytecodeNow, bytecodeDone; FrOutcome bytecode;
    const char* said;              /* an error that is reported already */
    bool ran;                      /* a script has run */
    int exit;                      /* of the last failure: 1, or 2 when nothing ran */
} au;

static bool auIsScript(long pid) {
#ifndef _WIN32
    const AuCall* x;
    for (x = au.top; x; x = x->up) if ((long)x->pid == pid) return true;
#endif
    (void)pid;
    return false;
}
static AuOwner* auOwnerOf(const PjLoaded* p) {   /* (NULL: the solution) */
    int i;
    for (i = 0; i < au.consent->owners->count; i++) if (((AuOwner*)au.consent->owners->items[i])->project == p) return (AuOwner*)au.consent->owners->items[i];
    return NULL;
}
static const char* auLabel(const AuOwner* a, bool publish) { return fcFmt(au.c, "%s (%s)", a->name, pjFileName(publish ? a->s.publish : a->s.build)); }

/* ---- the program of a script ---- */
typedef struct AuProgram { const char* file; FcList* libraries; const char* natives /* lines: standard|other, package, import, file */; } AuProgram;
static const char* auCacheRoot(FcCtx* c) { return nbCombine(c, nbCombine(c, nbCombine(c, gxLocalData(c), "fire"), "cache"), "automation"); }
/* where the debugger waits for this script (`--debug-script [<script>=]<address>`, as FIRE_DEBUG); NULL: nobody does */
static const char* auDebugOf(const char* entry) {
    const char* d = au.o->debugScript;
    const char* cut = d ? strstr(d, "=tcp:") : NULL;
    if (!d || !cut) return d;
    return auSamePath(pjFull(au.c, fcStrN(au.c, d, (size_t)(cut - d)), "."), entry) ? cut + 1 : NULL;
}
static const char* auProgramKey(FcCtx* c, const AuOwner* a, const char* entry) {
    FcSha256 h;
    size_t n = 0;
    uint8_t* prelude = fbReadFile(au.prelude, &n);
    int i;
    fcShaInit(&h);
    pjHashAdd(c, &h, auDebugOf(entry) ? "fire script program 1, for the debugger" : "fire script program 1");
    pjHashAdd(c, &h, nbNativeRoot ? nvSourceKey(c) : "-");
    if (prelude && n) fcShaUpdate(&h, prelude, n);
    free(prelude);
    pjHashAdd(c, &h, entry); pjHashAdd(c, &h, a->s.build); pjHashAdd(c, &h, a->s.publish);
    for (i = 0; a->block && i < a->block->references->count; i++) {
        const PjReference* r = (const PjReference*)a->block->references->items[i];
        pjHashAdd(c, &h, r->project); pjHashAdd(c, &h, r->package); pjHashAdd(c, &h, r->version);
    }
    for (i = 0; i < a->files->count; i++) {
        const char* path = (const char*)a->files->items[i];
        FcSha256 one;
        uint8_t* bytes = auFileBytes(c, au.o, path, &n);
        fcShaInit(&one);
        if (bytes && n) fcShaUpdate(&one, bytes, n);
        free(bytes);
        pjHashAdd(c, &h, path); pjHashAdd(c, &h, fcShaHex(c, &one));
    }
    gxHashPackages(c, &h, au.storeRoot);
    return fcStrN(c, fcShaHex(c, &h), 32);
}
static AuProgram* auProgramRead(FcCtx* c, const char* folder) {
    AuProgram* p = (AuProgram*)fcAlloc(c, sizeof *p);
    const char* list = nbCombine(c, folder, "libraries.txt");
    const char* natives = nbCombine(c, folder, "natives.txt");
    FcList* lines;
    int i;
    p->file = nbCombine(c, folder, "program.fbc");
    if (!nbFileExists(p->file) || !nbFileExists(list) || !nbFileExists(natives)) return NULL;
    p->libraries = fcListNew(c);
    lines = fgSplit(c, pjReadAllText(c, list), '\n');
    for (i = 0; i < lines->count; i++) {
        if (!*(const char*)lines->items[i]) continue;
        if (!nbFileExists((const char*)lines->items[i])) return NULL;   /* (the cache of the libraries was emptied) */
        fcListAdd(c, p->libraries, lines->items[i]);
    }
    p->natives = pjReadAllText(c, natives);
    utimes(p->file, NULL);   /* (used now: auCacheClean) */
    return p;
}
/* a program of the cache with the time it was used last */
typedef struct AuCached { const char* folder; int64_t used; } AuCached;
static int auCmpCached(const void* a, const void* b) { int64_t x = ((const AuCached*)a)->used, y = ((const AuCached*)b)->used; return x > y ? -1 : x < y ? 1 : 0; }
/* what nobody will use any more goes: every change of a script makes a new program. The newest AU_CACHE_KEEP stay, for a month; one of the last hour always (another
 * forge may be about to start it) */
#define AU_CACHE_KEEP 40
static void auCacheClean(FcCtx* c) {
    const char* root = auCacheRoot(c);
    FcList* names = fcListNew(c);
    AuCached* all;
    int64_t now = (int64_t)time(NULL);
    int i, n = 0;
    pjEnumerate(c, root, NULL, names);
    if (!names->count) return;
    all = (AuCached*)fcAlloc(c, sizeof *all * (size_t)names->count);
    for (i = 0; i < names->count; i++) {
        const char* name = (const char*)names->items[i];
        struct stat st;
        if (strlen(name) != 32 || strspn(name, "0123456789abcdef") != 32) continue;   /* (not ours) */
        all[n].folder = nbCombine(c, root, name);
        /* (without a program: one that did not compile, or one that is being made) */
        if (stat(nbCombine(c, all[n].folder, "program.fbc"), &st) != 0 && stat(all[n].folder, &st) != 0) continue;
        all[n].used = (int64_t)st.st_mtime;
        n++;
    }
    qsort(all, (size_t)n, sizeof *all, auCmpCached);
    for (i = 0; i < n; i++) {
        int64_t age = now - all[i].used;
        if (age > 3600 && (i >= AU_CACHE_KEEP || age > 30 * 24 * 3600)) trRemoveTree(all[i].folder);
    }
}
static bool auWriteWhole(FcCtx* c, const char* file, const void* data, size_t n) {   /* (two builds at once: never half a file) */
    const char* temp = fcFmt(c, "%s.%.8s.tmp", file, nbGuid(c));
    if (nbWriteBytes(c, temp, data, n) && rename(temp, file) == 0) return true;
    unlink(temp);
    return nbFileExists(file);
}
/* the program of a script; NULL: `bad` says why (its diagnostics are reported) */
static AuProgram* auCompile(const AuOwner* a, const char* entry, FrOutcome* bad) {
    FcCtx* c = au.c;
    FcCtx step;
    const char* folder = nbCombine(c, auCacheRoot(c), auProgramKey(c, a, entry));
    AuProgram* volatile p = auProgramRead(c, folder);
    void (*report)(const FcDiagnostic*) = fcOnReport;
    void (*warning)(const FcDiagnostic*) = pjOnWarning;
    void (*monitor)(int, const char*, int, int) = fcMonitorStepHook;
    int intWidth = pjProcessIntWidth, arrayWidth = fcProcessArrayWidth, types = fcProcessTypes, trace = fcProcessStackTrace, i;
    FcList* defines = nbCliDefines;
    FcBuf b = {0};
    const char* json = nbCombine(c, folder, "script.fireproj");
    if (p) return p;
    frCheckpoint();
    frFlushPending();
    frProgress(7, fcFmt(c, "Compiling %s", pjRelative(c, au.consent->root, entry)), 0, 0);
    auCacheClean(c);
    nbMkdirs(c, folder);
    /* a project of its own: the machine forge runs on, whatever the project of the script is for */
    fcBufStr(&b, "{\n  \"format\": 1,\n  \"name\": \"script\",\n  \"type\": \"exe\",\n  \"files\": [\"none.fire\"],\n  \"settings\": {\"intWidth\": 64, \"floatWidth\": 64, \"defines\": [\"AUTOMATION\"]},\n  \"references\": [");
    for (i = 0; a->block && i < a->block->references->count; i++) {
        const PjReference* r = (const PjReference*)a->block->references->items[i];
        fcBufStr(&b, i ? ", " : "");
        if (pjRefIsProject(r)) { fcBufStr(&b, "{\"project\": "); fjEscape(&b, pjFull(c, pjReplaceChar(c, r->project, '\\', '/'), a->directory), true); }
        else { fcBufStr(&b, "{\"package\": "); fjEscape(&b, r->package, true); if (r->version) { fcBufStr(&b, ", \"version\": "); fjEscape(&b, r->version, true); } }
        fcBufChar(&b, '}');
    }
    fcBufStr(&b, "]\n}\n");
    nbWriteText(c, json, fcBufDone(c, &b));
    fcOnReport = NULL; pjOnWarning = NULL; fcMonitorStepHook = NULL;
    pjProcessIntWidth = 0; fcProcessArrayWidth = 0; fcProcessTypes = -1; fcProcessStackTrace = -1; nbCliDefines = NULL;
    fcCtxInit(&step);
    step.collecting = true;
    FC_TRY(&step) {
        PjWorkspace* w = pjWorkspaceOpen(&step, json);
        PjLoaded* loaded = (PjLoaded*)w->members->items[0];
        PjPlan* plan;
        PjLinkIn in;
        FcStore* store = NULL;
        FcNatives* registry = NULL;
        FcLinked* linked;
        FcList* files = fcListNew(&step);
        FcList* context;
        FcList* libraries;
        FcBuf program = {0}, list = {0}, natives = {0};
        int q, k;
        loaded->project->type = PJ_LIBRARY;   /* (no file of its own is no mistake: its sources are named here) */
        plan = pjPlanCreate(w, loaded, false);
        loaded->project->type = PJ_EXE;
        plan->errors->count = 0;   /* (`none.fire` is not there; the libraries' problems come with their sources) */
        for (k = 0; k < plan->libraries->count; k++) { const PjLibrary* l = (const PjLibrary*)plan->libraries->items[k]; for (q = 0; q < l->project->problems->count; q++) fcListAdd(&step, plan->errors, l->project->problems->items[q]); }
        /* the classes of the scripts, the script last; the other script, circuits and boards stay out */
        for (k = 0; k < a->s.files->count; k++) {
            const char* f = (const char*)a->s.files->items[k];
            if (streq0(f, entry) || (a->s.build && streq0(f, a->s.build)) || (a->s.publish && streq0(f, a->s.publish)) || auIsSimulation(&step, f)) continue;
            if (pjDeclarationSource(&step, f)) fcListAdd(&step, files, (void*)f);
        }
        fcListAdd(&step, files, (void*)entry);
        context = fcListCopy(&step, files);
        for (k = 0; k < plan->libraries->count; k++) { const PjLibrary* l = (const PjLibrary*)plan->libraries->items[k]; for (q = 0; q < l->project->files->count; q++) fcListAdd(&step, context, l->project->files->items[q]); }
        pjReadSources(&step, plan->errors, files, a->name, "", plan->sources, context, plan->settings, pjPackageSpecs(&step, plan->packages, plan->libraries));
        if (plan->errors->count > 0) pjThrow(&step, fgJoin(&step, plan->errors, "\n"));
        plan->entryFile = entry;
        tcApplyOverlays(&step, au.o, plan);
        nvStoreRoot = au.storeRoot;
        memset(&in, 0, sizeof in);
        in.plan = plan; in.prelude = au.prelude; in.storeRoot = au.storeRoot; in.modeOverride = auDebugOf(entry) ? 0 : -1;   /* (a debug build names its sources: the breakpoints find their lines) */
        in.intWidthOverride = 64; in.floatWidthOverride = 64; in.storeOut = &store;
        linked = pjLink(&step, &in, &registry);
        libraries = nvEnsureLibraries(&step, linked, store, registry, NULL);
        fcBufStr(&program, ""); fcBufStr(&list, ""); fcBufStr(&natives, "");
        program.len = 0;
        fcProgramFileWrite(&step, linked, true, &program);
        for (k = 0; k < libraries->count; k++) { fcOut8(&list, fcFullPath(&step, ".", (const char*)libraries->items[k])); fcBufChar(&list, '\n'); }
        nfNativeTable(&step, linked, store, au.storeRoot, libraries, &natives);
        auWriteWhole(&step, nbCombine(&step, folder, "libraries.txt"), list.p, list.len);
        auWriteWhole(&step, nbCombine(&step, folder, "natives.txt"), natives.p, natives.len);
        auWriteWhole(&step, nbCombine(&step, folder, "program.fbc"), program.p, program.len);
        fcBufFree(&program); fcBufFree(&list); fcBufFree(&natives);
        for (k = 0; k < step.diags->count; k++) frDiagnostic((const FcDiagnostic*)step.diags->items[k]);
        p = auProgramRead(c, folder);
        if (!p) *bad = frFailure(c, 2, fcFmt(c, "The program of the script cannot be written into %s.", folder));
    } FC_CATCH(&step) {
        for (i = 0; i < step.diags->count; i++) frDiagnostic((const FcDiagnostic*)step.diags->items[i]);
        if (step.err.kind == FC_ERR_PROJECT || step.err.kind == FC_ERR_PACKAGE) *bad = frFailure(c, 1, fcFmt(c, "%s: %s", pjRelative(c, au.consent->root, entry), step.err.message));
        else if (pjIsCompileErrorKind(step.err.kind)) *bad = frCompileFailure(c, &step);   /* (every diagnostic with its file and line) */
        else *bad = frFailure(c, 2, fcFmt(c, "%s: internal: %s", pjRelative(c, au.consent->root, entry), step.err.message ? step.err.message : "?"));
        bad->error = au.said = fcStr(c, bad->error);
    } FC_END_TRY;
    fcCtxFree(&step);
    fcOnReport = report; pjOnWarning = warning; fcMonitorStepHook = monitor;
    pjProcessIntWidth = intWidth; fcProcessArrayWidth = arrayWidth; fcProcessTypes = types; fcProcessStackTrace = trace; nbCliDefines = defines;
    return p;
}

/* ---- paths: what the frame of a script says of them (as native/vm/vm_frame.c does) ---- */
#ifdef _WIN32
typedef DWORD (WINAPI* AuFinalFn)(HANDLE, LPWSTR, DWORD, DWORD);
static HANDLE auOpenPath(const char* path) {
    wchar_t* wide = fwWide(path);
    HANDLE h = wide ? CreateFileW(wide, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL) : INVALID_HANDLE_VALUE;
    free(wide);
    return h;
}
static const char* auExisting(FcCtx* c, const char* path) {
    AuFinalFn final = (AuFinalFn)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetFinalPathNameByHandleW");
    HANDLE h = auOpenPath(path);
    wchar_t wide[4096];
    char text[4096 * 3];
    char* p = text;
    DWORD n;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    n = final ? final(h, wide, 4096, 0) : 0;
    CloseHandle(h);
    if (!n || n >= 4096 || !WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, sizeof text, NULL, NULL)) return NULL;
    if (strncmp(p, "\\\\?\\", 4) == 0) p += 4;
    if (strncmp(p, "UNC\\", 4) == 0) return NULL;   /* (another computer) */
    return fcStr(c, fwSlashes(p));
}
static bool auIdentity(const char* path, uint64_t id[2]) {
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE h = auOpenPath(path);
    BOOL ok;
    if (h == INVALID_HANDLE_VALUE) return false;
    ok = GetFileInformationByHandle(h, &info);
    CloseHandle(h);
    if (!ok) return false;
    id[0] = info.dwVolumeSerialNumber; id[1] = ((uint64_t)info.nFileIndexHigh << 32) | info.nFileIndexLow;
    return true;
}
static bool auIsLink(const char* path) { DWORD a = fwAttributes(path); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT); }
#else
static const char* auExisting(FcCtx* c, const char* path) {
    char* r = realpath(path, NULL);
    const char* s = r ? fcStr(c, r) : NULL;
    free(r);
    return s;
}
static bool auIdentity(const char* path, uint64_t id[2]) {
    struct stat st;
    if (stat(path, &st) != 0) return false;
    id[0] = (uint64_t)st.st_dev; id[1] = (uint64_t)st.st_ino;
    return true;
}
static bool auIsLink(const char* path) { struct stat st; return lstat(path, &st) == 0 && S_ISLNK(st.st_mode); }
#endif
/* the path without links: what is there of it resolved, the rest as it is (nothing there can be a link). NULL: it cannot be resolved */
static const char* auReal(FcCtx* c, const char* full) {
    const char* at = pjTrimEndSep(c, full);
    const char* rest = "";
    for (;;) {
        const char* r = auExisting(c, at);
        const char* up;
        if (r) return *rest ? nbCombine(c, r, rest) : r;
        if (auIsLink(at)) return NULL;   /* (a link into nothing) */
        up = fcDirectoryName(c, at);
        if (!up || !*up || streq0(up, at)) return NULL;
        rest = *rest ? nbCombine(c, pjFileName(at), rest) : pjFileName(at);
        at = up;
    }
}
/* is `path` this folder or file, or below it? */
static bool auBelow(FcCtx* c, const char* path, const char* folder) {
    size_t n;
    if (!folder) return false;
    folder = pjTrimEndSep(c, folder);
    n = strlen(folder);
    if (n > 0 && folder[n - 1] == '/') n--;   /* (a root) */
    return strlen(path) >= n && auSamePath(fcStrN(c, path, n), fcStrN(c, folder, n)) && (path[n] == 0 || path[n] == '/');
}
static bool auNameProtected(FcCtx* c, const char* name) {
    const char* n = pjLower(c, name);
    return streq0(n, ".git") || streq0(n, ".hg") || streq0(n, ".svn") || streq0(n, "fire.native.json") || fcEndsWith(n, ".fireproj") || fcEndsWith(n, ".firesln");
}
/* the places of a solution a script does not write to (docs/spec/AUTOMATION.md section 4), as far as they are there: full paths */
static FcList* auProtectedPlaces(FcCtx* c) {
    static const char* const names[] = { ".git", ".hg", ".svn", "fire.native.json", "automation", NULL };
    FcList* r = fcListNew(c);
    int i, k;
    for (k = 0; names[k]; k++) { const char* p = nbCombine(c, au.consent->root, names[k]); if (nbFileExists(p) || nbDirExists(p)) fcListAdd(c, r, (void*)p); }
    for (i = 0; i < au.consent->owners->count; i++) {
        const AuOwner* a = (const AuOwner*)au.consent->owners->items[i];
        fcListAdd(c, r, (void*)a->file);
        for (k = 0; names[k]; k++) { const char* p = nbCombine(c, a->directory, names[k]); if (!fcListHasStr(r, p) && (nbFileExists(p) || nbDirExists(p))) fcListAdd(c, r, (void*)p); }
        for (k = 0; k < a->s.files->count; k++) if (!fcListHasStr(r, (const char*)a->s.files->items[k]) && !auBelow(c, (const char*)a->s.files->items[k], nbCombine(c, a->directory, "automation"))) fcListAdd(c, r, a->s.files->items[k]);
        if (a->s.build && !fcListHasStr(r, a->s.build)) fcListAdd(c, r, (void*)a->s.build);
        if (a->s.publish && !fcListHasStr(r, a->s.publish)) fcListAdd(c, r, (void*)a->s.publish);
    }
    /* (what any script of the run may start or load, and what a toolchain starts: it was confirmed as it is) */
    for (i = 0; i < au.consent->needs->count; i++) {
        const AuNeed* n = (const AuNeed*)au.consent->needs->items[i];
        for (k = 0; n->files && k < n->files->count; k++) {
            const char* real = auReal(c, (const char*)n->files->items[k]);
            if (!fcListHasStr(r, (const char*)n->files->items[k])) fcListAdd(c, r, n->files->items[k]);
            if (real && !fcListHasStr(r, real)) fcListAdd(c, r, (void*)real);
        }
    }
    return r;
}
/* the values of a kind of `needs` of the script as full paths */
static bool auListed(FcCtx* c, const AuOwner* a, const char* kind, const char* real, const FcList* protectedPlaces) {
    int i, k;
    for (i = 0; a->block && i < a->block->needs->count; i++) {
        const PjNeed* n = (const PjNeed*)a->block->needs->items[i];
        const char* path;
        const char* resolved;
        if (!streq0(n->kind, kind) || (path = auNeedPath(c, a->directory, n->value)) == NULL || (resolved = auReal(c, path)) == NULL || !auBelow(c, real, resolved)) continue;
        if (!protectedPlaces) return true;
        /* (a protected place: only by an entry for exactly it, not by one for a folder above it) */
        if (auNameProtected(c, pjFileName(resolved))) return true;
        for (k = 0; k < protectedPlaces->count; k++) { const char* p = auReal(c, (const char*)protectedPlaces->items[k]); if (p && auBelow(c, resolved, p)) return true; }
    }
    return false;
}
/* the folder with trust.json and secrets.json, or in it: by its path, and by what the file system says it is */
static bool auHidden(FcCtx* c, const char* path) {
    const char* dir = nbUserConfigDir(c);
    const char* real = dir ? auReal(c, dir) : NULL;
    const char* at;
    uint64_t own[2], other[2];
    if (!dir) return false;
    if (auBelow(c, path, dir) || (real && auBelow(c, path, real))) return true;
    if (!auIdentity(dir, own)) return false;
    for (at = path; at && *at; at = fcDirectoryName(c, at)) {
        const char* up = fcDirectoryName(c, at);
        if (auIdentity(at, other) && own[0] == other[0] && own[1] == other[1]) return true;
        if (!up || strlen(up) >= strlen(at)) break;
    }
    return false;
}
/* may the script write (delete), else read this path? NULL: yes; else what is wrong with it, as the VM says it */
static const char* auPathProblem(const AuCall* call, const char* full, bool writing) {
    FcCtx* c = au.c;
    const AuOwner* a = call->owner;
    const char* places[2];
    FcList* kept = writing ? auProtectedPlaces(c) : NULL;
    int i, k, count = writing ? 2 : 1;
    if (pjHasControl(full)) return fcFmt(c, "'%s' has a line break or a control character.", pjPrintable(c, full));
    places[0] = auReal(c, full);
    if (writing && !places[0] && auIsLink(full)) places[0] = "";   /* (a link into nothing is replaced, not followed: its own place counts) */
    places[1] = writing ? fcDirectoryName(c, pjTrimEndSep(c, full)) : NULL;
    if (places[1]) { places[1] = auReal(c, places[1]); if (places[1]) places[1] = nbCombine(c, places[1], pjFileName(pjTrimEndSep(c, full))); }
    for (i = 0; i < count; i++) {
        const char* p = places[i];
        const char* root = NULL;
        const char* rest;
        const char* roots[3];
        bool guarded = false;
        if (!p) return fcFmt(c, "'%s' cannot be resolved.", full);
        if (!*p) return fcFmt(c, "'%s' is a link into nothing.", full);
        if (auHidden(c, p)) return fcFmt(c, "%s '%s' - what fire keeps for the user is not for scripts", writing ? "writing" : "reading", full);
        roots[0] = auReal(c, au.consent->root); roots[1] = auReal(c, a->directory); roots[2] = call->temp ? auReal(c, call->temp) : NULL;
        for (k = 0; k < 3; k++) if (roots[k] && auBelow(c, p, roots[k])) { root = roots[k]; break; }
        if (writing && root && k < 2) {
            uint64_t ids[2], other[2];
            const char* at;
            FcList* parts = fgSplit(c, p + strlen(root), '/');
            for (k = 0; k < parts->count; k++) if (auNameProtected(c, (const char*)parts->items[k])) guarded = true;
            /* the places themselves: by their path, and by what the file system says they are (a link, another case, a second mount) */
            for (k = 0; k < kept->count && !guarded; k++) {
                const char* place = (const char*)kept->items[k];
                const char* real = auReal(c, place);
                if ((real && auBelow(c, p, real)) || auBelow(c, p, place)) { guarded = true; break; }
                if (!auIdentity(place, ids)) continue;
                for (at = p; strlen(at) > strlen(root); at = fcDirectoryName(c, at)) if (auIdentity(at, other) && ids[0] == other[0] && ids[1] == other[1]) { guarded = true; break; }
            }
        }
        if (root && !guarded) continue;
        if (auListed(c, a, "write", p, guarded ? kept : NULL)) continue;
        if (!writing && auListed(c, a, "read", p, NULL)) continue;
        if (!writing && (auBelow(c, p, auReal(c, au.storeRoot)) || auBelow(c, p, auReal(c, nbCombine(c, nbBaseDirectory, "Source"))) || auBelow(c, p, auReal(c, nbCombine(c, nbBaseDirectory, "Templates"))))) continue;
        rest = guarded ? "it is protected" : "it is outside of the frame";
        return fcFmt(c, "%s '%s' - %s; \"needs\" would have to list it: \"%s\": [\"%s\"]", writing ? "writing" : "reading", full, rest, writing ? "write" : "read", pjRelative(c, a->directory, full));
    }
    return NULL;
}
/* a file or folder a script lets forge delete: NULL, else why not (the bounds of `publish.clean`, and never a source or an asset) */
static const char* auDeleteProblem(const AuCall* call, const char* full) {
    FcCtx* c = au.c;
    const char* problem = auPathProblem(call, full, true);
    const char* real;
    int i, k;
    if (problem) return problem;
    real = auReal(c, full);
    if (!real) return NULL;
    if (nbDirExists(full)) {
        FcList* kept = auProtectedPlaces(c);
        problem = pjCleanProblem(c, au.w, full);
        if (!problem) problem = pjCleanProblem(c, au.w, real);
        if (problem) return fcFmt(c, "'%s' is not deleted: %s.", full, problem);
        for (i = 0; i < kept->count; i++) { const char* p = auReal(c, (const char*)kept->items[i]); if (p && auBelow(c, p, real)) return fcFmt(c, "'%s' is not deleted: %s is in it.", full, pjRelative(c, au.consent->root, (const char*)kept->items[i])); }
    }
    for (i = 0; i < au.consent->owners->count; i++) {
        const AuOwner* a = (const AuOwner*)au.consent->owners->items[i];
        const FcList* items = a->project ? a->project->items : pjSolutionItems(au.w, NULL, NULL);
        for (k = 0; k < items->count; k++) {
            const PjItem* it = (const PjItem*)items->items[k];
            const char* p = pjFull(c, it->path, a->directory);
            if (it->action == PJ_ACT_IGNORE) continue;
            if (auBelow(c, p, full) || auBelow(c, p, real)) return fcFmt(c, "'%s' is not deleted: %s is a file of %s.", full, it->path, a->name);
        }
    }
    return NULL;
}

/* ---- the frame ---- */
static bool auFrameLine(FcBuf* b, const char* word, const char* value) {
    if (!value || !*value) return true;
    if (pjHasControl(value)) return false;
    fcBufFmt(b, "%s ", word);
    fcOut8(b, value);
    fcBufChar(b, '\n');
    return true;
}
/* the file of the frame of a script in `folder` (it may write only into temp/ of it); NULL: a path has a line break */
static const char* auFrame(const AuOwner* a, const AuProgram* p, const char* folder, const char* temp) {
    FcCtx* c = au.c;
    FcBuf b = {0};
    FcList* kept = auProtectedPlaces(c);
    FcList* lines;
    const char* file = nbCombine(c, folder, "frame");
    bool ok;
    int i, k;
    fcBufStr(&b, "fire-frame 1\n");
    ok = auFrameLine(&b, "solution", au.consent->root);
    if (!auBelow(c, a->directory, au.consent->root)) ok = ok && auFrameLine(&b, "solution", a->directory);
    ok = ok && auFrameLine(&b, "temp", temp);
    /* (what the user trusts and keeps secret: also when `needs` has the home folder) */
    if (nbUserConfigDir(c)) ok = ok && auFrameLine(&b, "hide", nbUserConfigDir(c));
    /* (automation/ of every project, also where there is none yet: a script would run at the next build) */
    for (i = 0; i < kept->count; i++) ok = ok && auFrameLine(&b, "protect", (const char*)kept->items[i]);
    ok = ok && auFrameLine(&b, "protect", nbCombine(c, au.consent->root, "automation"));
    for (i = 0; i < au.consent->owners->count; i++) ok = ok && auFrameLine(&b, "protect", nbCombine(c, ((const AuOwner*)au.consent->owners->items[i])->directory, "automation"));
    ok = ok && auFrameLine(&b, "read", fcFullPath(c, ".", nbCombine(c, nbBaseDirectory, "Source")));
    ok = ok && auFrameLine(&b, "read", fcFullPath(c, ".", nbCombine(c, nbBaseDirectory, "Templates")));
    ok = ok && auFrameLine(&b, "read", fcFullPath(c, ".", au.storeRoot));
    lines = fgSplit(c, p->natives, '\n');
    for (i = 0; a->block && i < a->block->needs->count; i++) {
        const PjNeed* n = (const PjNeed*)a->block->needs->items[i];
        if (streq0(n->kind, "write") || streq0(n->kind, "read")) ok = ok && auFrameLine(&b, n->kind, auNeedPath(c, a->directory, n->value));
        else if (streq0(n->kind, "network")) ok = ok && auFrameLine(&b, "network", n->value);
        else if (streq0(n->kind, "environment")) ok = ok && auFrameLine(&b, "env", n->value);
        else if (streq0(n->kind, "run")) ok = ok && auFrameLine(&b, "run", auProgram(c, a->directory, n->value));
        else if (streq0(n->kind, "native")) {
            if (auIsLibraryFile(c, n->value)) ok = ok && auFrameLine(&b, "native", auNeedPath(c, a->directory, n->value));
            for (k = 0; k < lines->count; k++) {
                FcList* f = fgSplit(c, (const char*)lines->items[k], '\t');
                if (f->count == 4 && streq0((const char*)f->items[0], "other") && (pjIEq((const char*)f->items[1], n->value) || pjIEq((const char*)f->items[2], n->value))) ok = ok && auFrameLine(&b, "native", (const char*)f->items[3]);
            }
        }
    }
    for (k = 0; k < lines->count; k++) {
        FcList* f = fgSplit(c, (const char*)lines->items[k], '\t');
        if (f->count == 4 && streq0((const char*)f->items[0], "standard")) ok = ok && auFrameLine(&b, "native", (const char*)f->items[3]);
    }
    if (ok) ok = nbWriteBytes(c, file, b.p, b.len);
    fcBufFree(&b);
    return ok ? file : NULL;
}

/* ---- the process ---- */
#ifndef _WIN32
static bool auSpawn(AuCall* call, const char* vm, const char* frame, const AuProgram* p) {
    FcCtx* c = au.c;
    int in[2], out[2], err[2], i;
    pid_t parent = getpid();
    const char* pkg = tcPkgPath(c, p->libraries);
    const char* debug = auDebugOf(call->entry);
    const char* args[6];
    if (pipe(in) != 0) return false;
    if (pipe(out) != 0) { close(in[0]); close(in[1]); return false; }
    if (pipe(err) != 0) { close(in[0]); close(in[1]); close(out[0]); close(out[1]); return false; }
    args[0] = vm; args[1] = "run"; args[2] = fcFmt(c, "--frame=%s", frame); args[3] = p->file; args[4] = NULL;
    fflush(stdout);
    fflush(stderr);
    call->pid = fork();
    if (call->pid == 0) {
        setpgid(0, 0);
        tcEndWithForge(parent);
        signal(SIGPIPE, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        dup2(in[0], 0); dup2(out[1], 1); dup2(err[1], 2);
        for (i = 3; i < 1024; i++) close(i);
        if (chdir(call->owner->directory) != 0) _exit(126);
        if (*pkg) setenv("FIRE_PKG_PATH", pkg, 1); else unsetenv("FIRE_PKG_PATH");
        setenv("FIRE_SCRIPT_MARK", call->mark, 1);
        if (debug) setenv("FIRE_DEBUG", debug, 1); else unsetenv("FIRE_DEBUG");   /* (that of forge itself is for the program: `forge test`) */
        execv(vm, (char* const*)args);
        _exit(127);
    }
    close(in[0]); close(out[1]); close(err[1]);
    call->in = in[1]; call->out = out[0]; call->err = err[0];
    if (call->pid < 0) { close(call->in); close(call->out); close(call->err); return false; }
    fcntl(call->in, F_SETFL, fcntl(call->in, F_GETFL, 0) | O_NONBLOCK);
    fcntl(call->in, F_SETFD, FD_CLOEXEC); fcntl(call->out, F_SETFD, FD_CLOEXEC); fcntl(call->err, F_SETFD, FD_CLOEXEC);   /* (a compiler forge starts must not hold them) */
    return true;
}
static void auKill(AuCall* call) { if (!call->ended) { kill(-call->pid, SIGKILL); kill(call->pid, SIGKILL); } }
static void auHold(AuCall* call) {
    int status = 0;
    if (call->ended || call->stopped) return;
    kill(call->pid, SIGSTOP);
    if (waitpid(call->pid, &status, WUNTRACED) == call->pid && !WIFSTOPPED(status)) { call->ended = true; call->code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status); return; }
    call->stopped = true;
}
static void auGoOn(AuCall* call) { if (call->stopped) { call->stopped = false; kill(call->pid, SIGCONT); } }
/* -1: the end, 0: nothing yet, else bytes */
static long auReadPipe(int* fd, char* buf, size_t n) {
    ssize_t got = read(*fd, buf, n);
    if (got > 0) return (long)got;
    if (got < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
    close(*fd);
    *fd = -1;
    return -1;
}
static void auCheckEnd(AuCall* call) {
    int status = 0;
    if (!call->ended && waitpid(call->pid, &status, WNOHANG) == call->pid) { call->ended = true; call->code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0); }
}
static bool auWaitPipes(AuCall* call, bool* out, bool* err) {   /* false: both are closed */
    struct pollfd fds[2];
    int n;
    if (call->out < 0 && call->err < 0) return false;
    fds[0].fd = call->out; fds[0].events = POLLIN; fds[0].revents = 0;
    fds[1].fd = call->err; fds[1].events = POLLIN; fds[1].revents = 0;
    n = poll(fds, 2, call->ended ? 0 : 200);
    *out = n > 0 && fds[0].revents != 0;
    *err = n > 0 && fds[1].revents != 0;
    return true;
}
static void auAnswer(AuCall* call, const char* text, size_t n) {
    while (n > 0) {
        ssize_t put = write(call->in, text, n);
        struct pollfd fd;
        if (put > 0) { text += put; n -= (size_t)put; continue; }
        if (put < 0 && errno != EAGAIN && errno != EINTR) return;   /* (it has ended) */
        if (frCancel) { auKill(call); return; }                     /* (it does not read: nothing to wait for) */
        fd.fd = call->in; fd.events = POLLOUT; fd.revents = 0;
        poll(&fd, 1, 200);
    }
}
static void auCloseProcess(AuCall* call) {
    int status = 0;
    if (call->in >= 0) close(call->in);
    if (call->out >= 0) close(call->out);
    if (call->err >= 0) close(call->err);
    call->in = call->out = call->err = -1;
    if (!call->ended) { if (waitpid(call->pid, &status, 0) == call->pid) call->code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0); call->ended = true; }
    kill(-call->pid, SIGKILL);   /* (what it started and left behind) */
}
static int64_t auNow(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
#else
static int64_t auNow(void) { return (int64_t)GetTickCount64(); }
static bool auSpawn(AuCall* call, const char* vm, const char* frame, const AuProgram* p) {
    FcCtx* c = au.c;
    SECURITY_ATTRIBUTES sa;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
    HANDLE in = NULL, out = NULL, err = NULL;
    FcBuf line = {0}, env = {0};
    char* own = fwEnvironment();
    const char* e;
    const char* pkg = tcPkgPath(c, p->libraries);
    const char* debug = auDebugOf(call->entry);
    bool ok;
    memset(&sa, 0, sizeof sa);
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&in, &call->in, &sa, 1 << 20) || !CreatePipe(&call->out, &out, &sa, 1 << 16) || !CreatePipe(&call->err, &err, &sa, 1 << 16)) return false;
    SetHandleInformation(call->in, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(call->out, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(call->err, HANDLE_FLAG_INHERIT, 0);
    fcBufStr(&env, "");
    for (e = own; e && *e; e += strlen(e) + 1) {
        if (strncasecmp(e, "FIRE_PKG_PATH=", 14) == 0 || strncasecmp(e, "FIRE_SCRIPT_MARK=", 17) == 0 || strncasecmp(e, "FIRE_DEBUG=", 11) == 0) continue;
        fcBufStr(&env, e); fcBufChar(&env, 0);
    }
    free(own);
    if (*pkg) { fcBufFmt(&env, "FIRE_PKG_PATH=%s", pkg); fcBufChar(&env, 0); }
    if (debug) { fcBufFmt(&env, "FIRE_DEBUG=%s", debug); fcBufChar(&env, 0); }
    fcBufFmt(&env, "FIRE_SCRIPT_MARK=%s", call->mark); fcBufChar(&env, 0); fcBufChar(&env, 0);
    fcBufStr(&line, "");
    fwQuoteArg(&line, vm);
    fcBufStr(&line, " run ");
    fwQuoteArg(&line, fcFmt(c, "--frame=%s", frame));
    fcBufChar(&line, ' ');
    fwQuoteArg(&line, p->file);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in; si.hStdOutput = out; si.hStdError = err;
    call->job = CreateJobObjectA(NULL, NULL);
    memset(&info, 0, sizeof info);
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (call->job) SetInformationJobObject(call->job, JobObjectExtendedLimitInformation, &info, sizeof info);
    ok = fwCreateProcess(vm, line.p, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW, env.p, call->owner->directory, &si, &pi) != 0;
    if (ok) {
        if (call->job) AssignProcessToJobObject(call->job, pi.hProcess);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        call->process = pi.hProcess;
    }
    CloseHandle(in); CloseHandle(out); CloseHandle(err);
    if (!ok) { CloseHandle(call->in); CloseHandle(call->out); CloseHandle(call->err); if (call->job) CloseHandle(call->job); }
    fcBufFree(&line);
    fcBufFree(&env);
    return ok;
}
static void auKill(AuCall* call) { if (!call->ended) { if (call->job) TerminateJobObject(call->job, 137); else TerminateProcess(call->process, 137); } }
typedef LONG (WINAPI* AuSuspendFn)(HANDLE);
static void auHold(AuCall* call) {
    AuSuspendFn f = (AuSuspendFn)(void*)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtSuspendProcess");
    if (!call->ended && !call->stopped && f && f(call->process) >= 0) call->stopped = true;
}
static void auGoOn(AuCall* call) {
    AuSuspendFn f = (AuSuspendFn)(void*)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtResumeProcess");
    if (call->stopped && f) f(call->process);
    call->stopped = false;
}
static long auReadPipe(HANDLE* h, char* buf, size_t n) {
    DWORD avail = 0, got = 0;
    if (!PeekNamedPipe(*h, NULL, 0, NULL, &avail, NULL)) { CloseHandle(*h); *h = NULL; return -1; }
    if (avail == 0) return 0;
    if (ReadFile(*h, buf, avail < n ? avail : (DWORD)n, &got, NULL) && got > 0) return (long)got;
    return 0;
}
static void auCheckEnd(AuCall* call) {
    DWORD code = 0;
    if (!call->ended && WaitForSingleObject(call->process, 0) == WAIT_OBJECT_0) { GetExitCodeProcess(call->process, &code); call->ended = true; call->code = (int)code; }
}
static bool auWaitPipes(AuCall* call, bool* out, bool* err) {
    DWORD avail;
    int i;
    if (!call->out && !call->err) return false;
    for (i = 0; ; i++) {
        *out = call->out && (!PeekNamedPipe(call->out, NULL, 0, NULL, &avail, NULL) || avail > 0);
        *err = call->err && (!PeekNamedPipe(call->err, NULL, 0, NULL, &avail, NULL) || avail > 0);
        if (*out || *err || call->ended || i >= 40) return true;
        Sleep(5);
    }
}
static void auAnswer(AuCall* call, const char* text, size_t n) {
    while (n > 0) { DWORD put = 0; if (!WriteFile(call->in, text, n > 65536 ? 65536 : (DWORD)n, &put, NULL)) return; text += put; n -= put; }
}
static void auCloseProcess(AuCall* call) {
    DWORD code = 0;
    if (call->in) CloseHandle(call->in);
    if (call->out) CloseHandle(call->out);
    if (call->err) CloseHandle(call->err);
    call->in = call->out = call->err = NULL;
    if (!call->ended) { WaitForSingleObject(call->process, INFINITE); GetExitCodeProcess(call->process, &code); call->code = (int)code; call->ended = true; }
    CloseHandle(call->process);
    if (call->job) CloseHandle(call->job);
}
#endif

/* ---- what a script says ---- */
static const char* auMasked(const AuCall* call, const char* text) {
    int i;
    for (i = 0; i < call->secrets->count; i++) if (*(const char*)call->secrets->items[i]) text = fgReplace(au.c, text, (const char*)call->secrets->items[i], "***");
    return text;
}
/* the bytes of a script as text of forge: UTF-8, anything else as U+FFFD */
static const char* auFromUtf8(FcCtx* c, const char* bytes, size_t n) {
    const unsigned char* s = (const unsigned char*)bytes;
    FcBuf b = {0};
    size_t i = 0;
    fcBufStr(&b, "");
    while (i < n) {
        unsigned ch = s[i];
        int more = ch < 0x80 ? 0 : ch >= 0xC2 && ch < 0xE0 ? 1 : ch >= 0xE0 && ch < 0xF0 ? 2 : ch >= 0xF0 && ch < 0xF5 ? 3 : -1, k;
        uint32_t u = more <= 0 ? ch : ch & (0x3Fu >> more);
        for (k = 1; k <= more; k++) { if (i + (size_t)k >= n || (s[i + (size_t)k] & 0xC0) != 0x80) { more = -1; break; } u = u << 6 | (s[i + (size_t)k] & 0x3F); }
        if (more < 0) { fcBufUnit(&b, 0xFFFD); i++; continue; }
        i += (size_t)more + 1;
        if (u == 0) continue;
        if (u >= 0x10000) { u -= 0x10000; fcBufUnit(&b, (uint16_t)(0xD800 + (u >> 10))); fcBufUnit(&b, (uint16_t)(0xDC00 + (u & 0x3FF))); }
        else fcBufUnit(&b, (uint16_t)u);
    }
    return fcBufDone(c, &b);
}
/* the end of a script by an exception: `Unhandled exception of type 'X': text`, then a line for each call (`   at Name (build.fire:12)`) */
static bool auNoteError(AuCall* call, const char* line) {   /* true: not for the log (a step of forge failed: that is said with the place in the script at its end) */
    static const char* const type = "Unhandled exception of type '";
    const char* at;
    if (fcStartsWith(line, "   at ")) {
        const char* name = fcFmt(au.c, "(%s:", pjFileName(call->script));
        if (!call->errorLine && (at = strstr(line, name)) != NULL) call->errorLine = atoi(at + strlen(name));
        return call->quiet;
    }
    call->quiet = false;
    if (fcStartsWith(line, type) && (at = strstr(line, "': ")) != NULL) {
        const char* name = fcStrN(au.c, line + strlen(type), (size_t)(at - line) - strlen(type));
        call->quiet = fcEndsWith(name, "AutomationException");
        line = call->quiet || fcEndsWith(name, "SandboxException") ? at + 3 : fcFmt(au.c, "%s: %s", name, at + 3);
    }
    call->lastError = line;
    call->errorLine = 0;
    return call->quiet;
}
static void auSayLine(AuCall* call, const char* bytes, size_t n, bool error) {
    const char* line;
    while (n > 0 && (bytes[n - 1] == '\r' || bytes[n - 1] == '\n')) n--;
    line = auMasked(call, auFromUtf8(au.c, bytes, n));
    if (error && *line && auNoteError(call, line)) return;
    frLog(line);
}

/* ---- builds ---- */
#include "autoresources.c"
static AuAsk auPlainAsk(void) { AuAsk a; memset(&a, 0, sizeof a); a.clean = -1; return a; }
static const char* auMode(int mode) { return mode < 0 ? NULL : mode == 0 ? "debug" : mode == 2 ? "performance" : "release"; }
static const char* auAskKey(const AuAsk* a) {
    FcBuf b = {0};
    int i;
    fcBufFmt(&b, "%s|%s|%s|%s|%s|%d", a->target ? pjLower(au.c, a->target) : "", a->mode ? pjLower(au.c, a->mode) : "", a->engine ? a->engine : "", a->toolchain ? a->toolchain : "", a->output ? a->output : "", a->rebuild ? 1 : 0);
    for (i = 0; a->defines && i < a->defines->count; i++) fcBufFmt(&b, "|%s", (const char*)a->defines->items[i]);
    auResourcesKey(&b, a->resources);
    return fcBufDone(au.c, &b);
}
/* the options of the command line with those of the script in their place */
static TcOptions auOptions(const AuAsk* a) {
    TcOptions o = *au.o;
    o.targetName = a->target; o.engine = a->engine; o.toolchainName = a->toolchain; o.output = a->output; o.outputFile = a->output;
    o.mode = !a->mode ? -1 : pjIEq(a->mode, "debug") ? 0 : pjIEq(a->mode, "performance") ? 2 : 1;
    o.defines = a->defines ? a->defines : fcListNew(au.c);
    o.resources = a->resources;
    o.all = false;
    return o;
}
static PjPublishOptions auPublishOptions(const AuAsk* a) {
    PjPublishOptions p = pjPublishOptionsOf(a->toolchain, true, au.o->quick);
    p.target = a->target; p.mode = a->mode; p.engine = a->engine; p.output = a->output; p.defines = a->defines; p.folders = a->folders; p.clean = a->clean; p.rebuild = a->rebuild; p.resources = a->resources;
    return p;
}
/* where forge builds a project for these options, and for what (nothing is built) */
static void auPlace(PjLoaded* p, const AuAsk* ask, PjPublishBuild* b) {
    FcCtx* c = au.c;
    TcOptions o = auOptions(ask);
    PjBuildArgs a = frArgs(&o);
    PjPlan* plan = frPlan(c, &o, au.w, p);
    NbConfig* config = pjConfigFor(c, &a, p->project->filePath);
    FcBuf problem = {0};
    const char* volatile mode = NULL;
    memset(b, 0, sizeof *b);
    b->plan = plan; b->config = config; b->diagnostics = fcListNew(c);
    if (p->project->type == PJ_LIBRARY) { b->engine = "package"; b->mode = "release"; b->output = pjPackagePathFor(c, plan, o.output); return; }
    fcBufStr(&problem, "");
    b->engine = pjChooseEngine(c, o.engine, plan->settings->engine ? plan->settings->engine : config->engine, o.targetName ? o.targetName : plan->settings->target, config, &problem);
    if (!b->engine) pjThrow(c, pjTrim(c, fcBufDone(c, &problem)));
    if (streq0(b->engine, "native")) {
        b->target = nbResolveTarget(c, config, o.targetName ? o.targetName : plan->settings->target);
        b->toolchain = frToolchainFor(c, &o, config, b->target, plan);
    }
    if (!o.linkage && plan->settings->linkage) config->linkage = plan->settings->linkage;
    FC_TRY(c) {
        mode = frModeName(c, &o, plan, au.prelude, au.storeRoot, b->target, au.po);
    } FC_CATCH(c) {
        if (!pjIsCompileErrorKind(c->err.kind)) fcRethrow(c);
        mode = "release";   /* (it does not compile yet: the script may be about to write what is missing) */
    } FC_END_TRY;
    b->mode = mode;
    b->tag = pjBuildTag(c, mode, b->target, b->toolchain);
    if (o.output || plan->settings->output) b->output = o.output ? o.output : plan->settings->output;
    else if (b->toolchain && streq0(nbKind(b->toolchain), "files")) b->output = pjOutputFolder(c, p->project->directory, b->tag);
    else b->output = pjProgramPath(c, p->project->directory, p->project->name, b->tag, b->target ? b->target->programExtension : NV_EXTENSION);
    b->output = pjFull(c, b->output, ".");
}
/* what `run`, `test` and `bytecode` do themselves for the project they are about */
static bool auIsOwnStep(const PjLoaded* p, const AuAsk* ask) {
    AuAsk plain = *ask;
    plain.resources = NULL;   /* (the step takes them: auStepResources) */
    return !au.publishing && (au.o->command == TC_RUN || au.o->command == TC_TEST || au.o->command == TC_BYTECODE) && (p == au.selected || (au.o->command == TC_TEST && !au.selected))
        && streq0(auAskKey(&plain), auAskKey(&au.ask));
}
static PjPublishBuild* auPublishPlace(PjLoaded* p, const AuAsk* ask, const char** error) {
    FcCtx* c = au.c;
    PjPublishOptions o = auPublishOptions(ask);
    PjPublishBuild* b = (PjPublishBuild*)fcAlloc(c, sizeof *b);
    FcBuf* log = pjMonitorOut;
    PjPublishResult* bad;
    pjMonitorOut = NULL;
    bad = pjPublishBuild(c, au.po, au.w, p, &o, au.prelude, au.storeRoot, true, b);
    pjMonitorOut = log;
    *error = bad ? bad->error : NULL;
    return bad ? NULL : b;
}
/* the place of the step of a script: the build or the publish of its project */
static PjPublishBuild* auStepPlace(PjLoaded* p, const AuAsk* ask, const char** error) {
    PjPublishBuild* b;
    *error = NULL;
    if (au.publishing) return auPublishPlace(p, ask, error);
    b = (PjPublishBuild*)fcAlloc(au.c, sizeof *b);
    auPlace(p, ask, b);
    if (auIsOwnStep(p, ask)) {
        b->output = au.o->command == TC_BYTECODE && au.o->outputFile ? pjFull(au.c, au.o->outputFile, ".") : pjProgramPath(au.c, p->project->directory, p->project->name, "debug", NV_EXTENSION);
        b->engine = "vm"; b->target = NULL; b->toolchain = NULL; b->tag = "debug";
    }
    return b;
}
static const char* auFolderOf(const PjPublishBuild* b) { const char* full = pjFull(au.c, b->output, "."); return nbDirExists(full) ? full : fcDirectoryName(au.c, full); }
static AuBuilt* auBuiltOf(PjLoaded* p, const PjPublishBuild* b, bool upToDate, int warningsBefore, int64_t from) {
    AuBuilt* r = (AuBuilt*)fcAlloc(au.c, sizeof *r);
    r->project = p;
    r->target = b->target ? b->target->name : fgHostTarget()->name;
    r->arch = p->project->type == PJ_LIBRARY ? "" : pjBuildTag(au.c, NULL, b->target, b->toolchain);
    r->mode = b->mode; r->version = b->plan ? b->plan->settings->version : pjMergeSettings(au.c, p, au.w)->version; r->program = pjFull(au.c, b->output, "."); r->folder = auFolderOf(b);
    r->upToDate = upToDate; r->warnings = frWarningCount - warningsBefore; r->ms = (long long)(auNow() - from);
    return r;
}
/* a place forge is to write to for a script: in its frame - or, for what the project file of `p` says (NULL: the script says it), in that of the scripts of `p`: its `needs` are
 * confirmed as well */
static const char* auOutOfFrame(PjLoaded* p, const char* path) {
    const char* problem = auPathProblem(au.top, pjFull(au.c, path, "."), true);
    AuOwner* a = problem && p ? auOwnerOf(p) : NULL;
    AuCall own;
    if (!a || a == au.top->owner || !auHasScript(a)) return problem;
    memset(&own, 0, sizeof own);
    own.owner = a;
    return auPathProblem(&own, pjFull(au.c, path, "."), true);
}
/* what a script lets forge write lies in its frame: `output`, and out/ and obj/ of the project that is built (which may lie outside of the solution, but not lead out of
 * its own folder) */
static const char* auNotOutside(const PjLoaded* p, const char* output) {
    static const char* const own[] = { "out", "obj" };
    FcCtx* c = au.c;
    int i;
    if (!au.top) return NULL;
    for (i = 0; p && i < 2; i++) {
        const char* folder = nbCombine(c, p->project->directory, own[i]);
        const char* real = auReal(c, folder);
        const char* bad = real && auBelow(c, real, auReal(c, p->project->directory)) ? NULL : auPathProblem(au.top, folder, true);
        if (bad) return bad;
    }
    return output ? auPathProblem(au.top, pjFull(c, output, "."), true) : NULL;
}
/* the build forge has, without a script (in a publish: its build). NULL: good; the diagnostics are reported */
static const char* auBuiltin(PjLoaded* p, const AuAsk* ask, bool asRef, FcList* out, PjPublishBuild* made) {
    FcCtx* c = au.c;
    int warnings = frWarningCount, i;
    int64_t from = auNow();
    const char* bad;
    PjSettings* settings = pjMergeSettings(c, p, au.w);
    if ((bad = auNotOutside(p, ask->output ? ask->output : settings->output)) != NULL) return bad;
    if (ask->resources && p->project->type == PJ_LIBRARY) return fcFmt(c, "'%s' is a library: Resources are for a program (a library names its files with new Resource(\"path\")).", p->project->name);
    if (au.publishing && !(asRef && p->project->type == PJ_LIBRARY)) {
        PjPublishOptions o = auPublishOptions(ask);
        PjPublishBuild* b = made ? made : (PjPublishBuild*)fcAlloc(c, sizeof *b);
        PjPublishResult* f = pjPublishBuild(c, au.po, au.w, p, &o, au.prelude, au.storeRoot, false, b);
        const FcList* said = f ? f->diagnostics : b->diagnostics;
        frFlushPending();
        for (i = 0; said && i < said->count; i++) frDiagnostic((const FcDiagnostic*)said->items[i]);
        if (f) return f->error;
        b->diagnostics = fcListNew(c);   /* (said) */
        fcListAdd(c, out, auBuiltOf(p, b, b->upToDate, warnings, from));
        return NULL;
    }
    if (auIsOwnStep(p, ask)) {
        const char* error = NULL;
        PjPublishBuild* b;
        auStepResources(p, ask->resources);
        if (au.o->command == TC_BYTECODE) {
            au.bytecodeNow = true;
            au.bytecode = frBytecode(c, au.o, au.prelude, au.storeRoot);
            au.bytecodeNow = false;
            if (au.bytecode.exit != 0) { au.said = au.bytecode.error; return au.bytecode.error ? au.bytecode.error : "the build failed"; }
            au.bytecodeDone = true;
        }
        /* (`run` and `test` compile the program into the memory of the process that runs it: after the script) */
        b = auStepPlace(p, ask, &error);
        if (error) return error;
        fcListAdd(c, out, auBuiltOf(p, b, false, warnings, from));
        if (au.o->command != TC_BYTECODE) ((AuBuilt*)out->items[out->count - 1])->program = "";
        return NULL;
    }
    {
        TcOptions o = auOptions(ask);
        PjPlan* plan = frPlan(c, &o, au.w, p);
        PjPublishBuild b;
        FrOutcome r;
        if (p->project->type == PJ_LIBRARY) {
            memset(&b, 0, sizeof b);
            b.mode = "release"; b.output = pjPackagePathFor(c, plan, ask->output);
            if (!asRef) {
                b.output = pjPackLibrary(c, au.po, plan, ask->output, au.prelude, au.storeRoot, true);
                frLog(fcFmt(c, "%s (package, import \"%s\")", b.output, pjImportName(c, p->project)));
                frOutput("package", b.output);
            }
            fcListAdd(c, out, auBuiltOf(p, &b, false, warnings, from));
            return NULL;
        }
        auPlace(p, ask, &b);
        r = frBuildProgram(c, &o, plan, ask->output ? ask->output : plan->settings->output, false, au.prelude, au.storeRoot, au.po);
        if (r.exit != 0) { au.said = r.error; return r.error ? r.error : "the build failed"; }
        b.output = r.summary ? r.summary : b.output;
        fcListAdd(c, out, auBuiltOf(p, &b, false, warnings, from));
        return NULL;
    }
}
static const char* auRunScript(AuOwner* a, bool publish, bool asRef, const AuAsk* ask, FcList* folders, AuCall** ran);
/* the way back to a script that is running already (`App (build.fire) -> Tool (build.fire) -> App`); NULL: it is not */
static const char* auCircle(const AuOwner* a, bool publish) {
    const AuCall* x;
    FcList* names;
    for (x = au.top; x; x = x->up) if (x->owner == a && x->publish == publish) break;
    if (!x) return NULL;
    names = fcListNew(au.c);
    fcListAdd(au.c, names, (void*)a->name);
    for (x = au.top; x; x = x->up) { fcListInsert(au.c, names, 0, (void*)auLabel(x->owner, x->publish)); if (x->owner == a && x->publish == publish) break; }
    return fcFmt(au.c, "The scripts wait for each other: %s.", fgJoin(au.c, names, " -> "));
}
static const char* auBuild(PjLoaded* p, const AuAsk* ask, bool asRef, FcList* out, PjPublishBuild* made);
/* the scripts of the projects `p` refers to, once in a run: they may write sources */
static const char* auRefs(PjLoaded* p, const AuAsk* ask) {
    FcCtx* c = au.c;
    FcList* order = fcListNew(c);
    FcList* visited = fcListNew(c);
    int i;
    AuAsk refAsk = *ask;
    refAsk.output = NULL; refAsk.folders = NULL; refAsk.clean = -1; refAsk.rebuild = false; refAsk.resources = NULL;
    auVisit(au.w, p, visited, order);
    for (i = 0; i < order->count; i++) {
        PjLoaded* r = (PjLoaded*)order->items[i];
        const AuOwner* a = auOwnerOf(r);
        const char* error;
        if (r == p || !a || !a->s.build) continue;
        if ((error = auBuild(r, &refAsk, true, fcListNew(c), NULL)) != NULL) return error;
    }
    return NULL;
}
/* builds a project: by its script, if it has one and that one does not ask for it itself. `made` (of a publish; may be NULL): what was built */
static const char* auBuild(PjLoaded* p, const AuAsk* ask, bool asRef, FcList* out, PjPublishBuild* made) {
    FcCtx* c = au.c;
    AuOwner* a = auOwnerOf(p);
    const char* error;
    int i;
    if (a && a->s.build && !(au.top && au.top->owner == a && !au.top->publish)) {
        const char* key = fcFmt(c, "%s|%d%d|%s", p->project->filePath, asRef ? 1 : 0, au.publishing ? 1 : 0, auAskKey(ask));
        FcList* before = (FcList*)fcDictGet(au.done, key);
        AuCall* call = NULL;
        if (!before) {
            if ((error = auCircle(a, false)) != NULL) return error;
            if ((error = auRefs(p, ask)) != NULL) return error;
            if ((error = auRunScript(a, false, asRef, ask, NULL, &call)) != NULL) return error;
            before = call->results;
            if (!ask->rebuild) fcDictPut(au.done, key, before);
        }
        if (before->count == 0 && made) return auBuiltin(p, ask, asRef, out, made);   /* (a publish needs a program) */
        for (i = 0; i < before->count; i++) fcListAdd(c, out, before->items[i]);
        if (made) { PjPublishBuild* b = auPublishPlace(p, ask, &error); if (!b) return error; *made = *b; made->diagnostics = fcListNew(c); made->upToDate = ((AuBuilt*)before->items[before->count - 1])->upToDate; }
        return NULL;
    }
    if (!(au.top && au.top->owner == a) && (error = auRefs(p, ask)) != NULL) return error;
    return auBuiltin(p, ask, asRef, out, made);
}
static AuBuilt* auPublishedOf(PjLoaded* p, const PjPublishResult* r, int warnings, int64_t from) {
    FcCtx* c = au.c;
    AuBuilt* b = (AuBuilt*)fcAlloc(c, sizeof *b);
    const char* folder = r->folders && r->folders->count > 0 ? (const char*)r->folders->items[0] : NULL;
    b->project = p; b->published = true; b->version = r->version; b->mode = r->mode ? r->mode : ""; b->program = r->program ? pjFull(c, r->program, ".") : ""; b->upToDate = r->upToDate;
    b->target = r->targetName && !streq0(r->targetName, "vm") ? r->targetName : fgHostTarget()->name;
    b->folder = r->program ? nbDirExists(b->program) ? b->program : fcDirectoryName(c, b->program) : "";
    b->arch = p->project->type == PJ_LIBRARY ? "" : r->arch ? r->arch : "";
    b->folders = r->folders; b->files = fcListNew(c);
    b->warnings = frWarningCount - warnings; b->ms = (long long)(auNow() - from);
    if (folder && au.run) FC_DICT_EACH(au.run->files, e) if (((const PjPublished*)e->value)->project == p && fcStartsWith((const char*)e->key, fcFmt(c, "%s/", folder))) fcListAdd(c, b->files, (void*)e->key);
    return b;
}
static void auReportPublished(const FcList* results) {
    int i, k;
    frFlushPending();
    for (i = 0; i < results->count; i++) {
        const PjPublishResult* p = (const PjPublishResult*)results->items[i];
        for (k = 0; p->diagnostics && k < p->diagnostics->count; k++) frDiagnostic((const FcDiagnostic*)p->diagnostics->items[k]);
        frSetProject(p->project->project->name);
        for (k = 0; k < p->folders->count; k++) frOutput("publish", (const char*)p->folders->items[k]);
        frProjectResult(p->project->project->name, p->ok, p->skipped, p->upToDate, p->error);
    }
    frSetProject(NULL);
}
/* Publish of a project: forge's own, or by publish.fire (auPublishByScript, the hook of pjPublishOne) */
static const char* auPublish(PjLoaded* p, const AuAsk* ask, FcList* out) {
    FcCtx* c = au.c;
    PjPublishOptions o = auPublishOptions(ask);
    PjPublishRun fresh;
    PjPublishRun* run = au.run;
    PjLoaded* skip = au.skipPublish;
    PjPublishResult* r;
    FcList* one = fcListNew(c);
    const char* problem;
    bool publishing = au.publishing;
    int warnings = frWarningCount, i;
    int64_t from = auNow();
    AuOwner* a = auOwnerOf(p);
    PjSettings* settings = pjMergeSettings(c, p, au.w);
    if ((problem = auNotOutside(p, ask->output ? ask->output : settings->output)) != NULL) return problem;
    if (au.top) {
        const FcList* targets = ask->folders && ask->folders->count > 0 ? ask->folders : pjPublishTargetFolders(c, p, au.w->solution ? au.w->solution->directory : NULL, "x");
        for (i = 0; i < targets->count; i++) if ((problem = auOutOfFrame(ask->folders && ask->folders->count > 0 ? NULL : p, (const char*)targets->items[i])) != NULL) return problem;
    }
    if (a && au.top && au.top->owner == a && au.top->publish) { au.skipPublish = p; au.top->publishedHere = true; }
    if (!run) {
        fresh.projects = fcListNew(c); fresh.files = fcDictNew(c, FC_KEY_STR); fresh.folders = fcListNew(c); fresh.shared = fcListNew(c);
        fcListAdd(c, fresh.projects, p);
        run = &fresh;
    }
    au.run = run; au.publishing = true;
    r = pjPublishOne(c, au.po, au.w, run, p, &o, au.prelude, au.storeRoot);
    au.publishing = publishing; au.skipPublish = skip;
    fcListAdd(c, one, r);
    auReportPublished(one);
    if (r->ok) fcListAdd(c, out, auPublishedOf(p, r, warnings, from));
    au.run = run == &fresh ? NULL : run;
    return r->ok ? NULL : r->error ? r->error : "the publish failed";
}
static const char* auSolutionBuild(const AuAsk* ask, FcList* out);
static const char* auSolutionPublish(const AuAsk* ask, FcList* out);

/* the hooks of a publish (project/publisher.c) */
static AuAsk auAskOfPublish(const PjLoaded* p, const PjPublishOptions* o) {
    const PjPublish* s = p->project->publish;
    PjSettings* settings = pjMergeSettings(au.c, p, au.w);
    AuAsk a = auPlainAsk();
    a.target = o->target ? o->target : s && s->target ? s->target : settings->target;
    a.mode = o->mode ? o->mode : s && s->mode ? s->mode : "release";
    a.engine = o->engine ? o->engine : s && s->engine ? s->engine : settings->engine;
    a.toolchain = o->toolchain ? o->toolchain : s && s->toolchain ? s->toolchain : NULL;
    a.output = o->output; a.defines = o->defines; a.rebuild = o->rebuild; a.folders = o->folders; a.resources = o->resources;
    a.clean = o->clean >= 0 ? o->clean : s ? s->clean == 1 : 0;
    return a;
}
static PjPublishResult* auPublishFailed(PjLoaded* p, const AuAsk* ask, const char* error) { return pjPublishFail(au.c, p, error, NULL, ask->engine ? ask->engine : "", ask->mode ? ask->mode : ""); }
static PjPublishResult* auPublishBuildHook(FcCtx* c, PjWorkspace* w, PjPublishRun* run, PjLoaded* p, const PjPublishOptions* options, PjPublishBuild* out, bool* handled) {
    AuAsk ask = auAskOfPublish(p, options);
    PjPublishRun* before = au.run;
    bool publishing = au.publishing;
    const char* error;
    (void)c; (void)w;
    *handled = true;
    au.run = run; au.publishing = true;
    error = auBuild(p, &ask, false, fcListNew(au.c), out);
    au.run = before; au.publishing = publishing;
    return error ? auPublishFailed(p, &ask, error) : NULL;
}
static PjPublishResult* auPublishScriptHook(FcCtx* c, PjWorkspace* w, PjPublishRun* run, PjLoaded* p, const PjPublishOptions* options, bool* handled) {
    AuOwner* a = auOwnerOf(p);
    AuAsk ask = auAskOfPublish(p, options);
    AuCall* call = NULL;
    PjPublishBuild* b;
    PjPublishRun* before = au.run;
    PjPublishResult* r;
    FcList* folders;
    FcList* placed;
    const char* error = NULL;
    const char* into = NULL;
    bool publishing = au.publishing, installer = pjIsInstallerOf(w, p);
    int i, k;
    if (!a || !a->s.publish || au.skipPublish == p) return NULL;
    *handled = true;
    if ((error = auCircle(a, true)) != NULL) return auPublishFailed(p, &ask, error);
    if ((error = auRefs(p, &ask)) != NULL) return auPublishFailed(p, &ask, error);
    if (!(b = auPublishPlace(p, &ask, &error))) return auPublishFailed(p, &ask, error);
    if (installer && b->toolchain && streq0(nbKind(b->toolchain), "files")) into = pjInstallerName(c, w->solution, b->plan->settings, pjPublishTag(c, b));
    folders = pjPublishFoldersOf(c, w, p, options, b, into);
    if (!installer && w->solution && p->project->type == PJ_EXE && !pjOwnTargets(p->project) && !(options->folders && options->folders->count > 0))
        for (i = 0; i < folders->count; i++) if (!fcListHasStr(run->shared, (const char*)folders->items[i])) fcListAdd(c, run->shared, folders->items[i]);
    for (i = 0; i < folders->count; i++) {
        const char* folder = (const char*)folders->items[i];
        AuCall probe;
        memset(&probe, 0, sizeof probe);
        probe.owner = a;
        if ((error = auPathProblem(&probe, folder, true)) != NULL) return auPublishFailed(p, &ask, error);   /* (publish.targets of a project with scripts: what its scripts may write) */
        if (ask.clean == 1 && !(installer && !into)) pjPublishClean(c, w, run, p, folder, installer, options->folders && options->folders->count > 0);
        if (!nbMkdirs(c, folder) && !nbDirExists(folder)) return auPublishFailed(p, &ask, fcFmt(c, "%s: Could not create the folder.", folder));
        if (!fcListHasStr(run->folders, folder)) fcListAdd(c, run->folders, (void*)folder);
    }
    au.run = run; au.publishing = true;
    error = auRunScript(a, true, false, &ask, folders, &call);
    au.run = before; au.publishing = publishing;
    if (error) return auPublishFailed(p, &ask, error);
    r = (PjPublishResult*)fcAlloc(c, sizeof *r);
    r->project = p; r->ok = true; r->engine = b->engine; r->mode = b->mode; r->program = b->output; r->folders = folders; r->diagnostics = fcListNew(c); r->filesCopied = call->copied;
    r->targetName = b->target ? b->target->name : streq0(b->engine, "vm") ? "vm" : NULL;
    r->arch = pjPublishTag(c, b);
    r->version = call->results->count > 0 ? ((AuBuilt*)call->results->items[call->results->count - 1])->version : b->plan->settings->version;
    r->upToDate = call->results->count > 0;
    for (i = 0; i < call->results->count; i++) if (!((AuBuilt*)call->results->items[i])->upToDate) r->upToDate = false;
    if (call->publishedHere) return r;
    /* what a publish has besides: the copies for the other folders of publish.targets, the mark of a folder that forge may empty */
    placed = fcListNew(c);
    FC_DICT_EACH(run->files, e) if (((const PjPublished*)e->value)->project == p && fcStartsWith((const char*)e->key, fcFmt(c, "%s/", (const char*)folders->items[0]))) {
        PjCopyItem* item = (PjCopyItem*)fcAlloc(c, sizeof *item);
        item->source = (const char*)e->key;
        item->relativePath = (const char*)e->key + strlen((const char*)folders->items[0]) + 1;
        if (nbFileExists(item->source)) fcListAdd(c, placed, item);
    }
    for (i = 0; i < folders->count; i++) {
        const char* folder = (const char*)folders->items[i];
        PjCopyResult cr;
        if (i > 0) {
            if ((error = pjPublishConflict(c, run, p, placed, folder)) != NULL) return auPublishFailed(p, &ask, error);
            cr = pjContentCopyTo(c, placed, folder);
            for (k = 0; k < cr.problems->count; k++) return auPublishFailed(p, &ask, fcFmt(c, "%s: %s", folder, (const char*)cr.problems->items[k]));
            r->filesCopied += cr.copied->count;
            pjLog(fcFmt(c, "%s: %s: %d file%s copied%s", p->project->name, folder, cr.copied->count, cr.copied->count == 1 ? "" : "s", cr.upToDate > 0 ? fcFmt(c, ", %d up to date", cr.upToDate) : ""));
        }
        if (!installer || into) pjPublishMark(c, p, folder, options->quick >= 0 && streq0(b->engine, "native") ? fcFmt(c, " %s: a quick build for tests, not a release.", nbQuickLabel(c, options->quick, NULL)) : "");
    }
    return r;
}
/* Solution.Build: all projects in the order of their references (frBuildAll), or by the script of the solution */
static const char* auSolutionBuild(const AuAsk* ask, FcList* out) {
    FcCtx* c = au.c;
    AuOwner* a = auOwnerOf(NULL);
    const char* error;
    int warnings = frWarningCount, i;
    int64_t from = auNow();
    if (a && a->s.build && !(au.top && au.top->owner == a && !au.top->publish)) {
        AuCall* call = NULL;
        if ((error = auCircle(a, false)) != NULL) return error;
        if ((error = auRunScript(a, false, false, ask, NULL, &call)) != NULL) return error;
        for (i = 0; i < call->results->count; i++) fcListAdd(c, out, call->results->items[i]);
        return NULL;
    }
    {
        TcOptions o = auOptions(ask);
        FcList* order = pjBuildOrder(au.w);
        FrOutcome r;
        o.output = NULL;
        for (i = 0; i < order->count; i++) if ((error = auNotOutside((PjLoaded*)order->items[i], pjMergeSettings(c, (PjLoaded*)order->items[i], au.w)->output)) != NULL) return error;
        r = frBuildAll(c, &o, au.w, au.prelude, au.storeRoot, au.po);
        if (r.exit != 0) return r.error ? r.error : r.summary ? r.summary : "the build failed";
        for (i = 0; i < order->count; i++) {
            PjPublishBuild b;
            auPlace((PjLoaded*)order->items[i], ask, &b);
            fcListAdd(c, out, auBuiltOf((PjLoaded*)order->items[i], &b, false, warnings, from));
        }
        return NULL;
    }
}
static const char* auSolutionPublish(const AuAsk* ask, FcList* out) {
    FcCtx* c = au.c;
    AuOwner* a = auOwnerOf(NULL);
    const char* error;
    int warnings = frWarningCount, i;
    int64_t from = auNow();
    if (a && a->s.publish && !(au.top && au.top->owner == a && au.top->publish)) {
        AuCall* call = NULL;
        if ((error = auCircle(a, true)) != NULL) return error;
        if ((error = auRunScript(a, true, false, ask, NULL, &call)) != NULL) return error;
        for (i = 0; i < call->results->count; i++) fcListAdd(c, out, call->results->items[i]);
        return NULL;
    }
    {
        PjPublishOptions o = auPublishOptions(ask);
        PjPublishRun* before = au.run;
        bool publishing = au.publishing, ok = true;
        FcList* results;
        const FcList* members = au.w->members;
        o.includeDisabled = !au.w->solution;
        for (i = 0; au.top && i < members->count; i++) {
            PjLoaded* p = (PjLoaded*)members->items[i];
            const FcList* targets;
            int k;
            if (!pjPublishes(p->project)) continue;
            if ((error = auNotOutside(p, pjMergeSettings(c, p, au.w)->output)) != NULL) return error;
            targets = pjPublishTargetFolders(c, p, au.w->solution ? au.w->solution->directory : NULL, "x");
            for (k = 0; k < targets->count; k++) if ((error = auOutOfFrame(p, (const char*)targets->items[k])) != NULL) return error;
        }
        au.publishing = true;
        results = pjPublish(c, au.po, au.w, au.w->solution ? NULL : fcListCopy(c, au.w->members), &o, au.prelude, au.storeRoot, &ok);
        au.publishing = publishing; au.run = before;
        auReportPublished(results);
        for (i = 0; i < results->count; i++) {
            const PjPublishResult* r = (const PjPublishResult*)results->items[i];
            if (r->ok) fcListAdd(c, out, auPublishedOf(r->project, r, warnings, from));
        }
        if (!ok) {
            for (i = 0; i < results->count; i++) { const PjPublishResult* r = (const PjPublishResult*)results->items[i]; if (!r->ok && r->error) return fcFmt(c, "%s: %s", r->project->project->name, r->error); }
            return pjPublishSummary;
        }
        return NULL;
    }
}

/* ---- the calls of the package `automation` ---- */
static void auJsonStr(FcBuf* b, const char* name, const char* value) { if (b->len && b->p[b->len - 1] != '{') fcBufChar(b, ','); fcBufFmt(b, "\"%s\":", name); if (value) fjEscape(b, value, true); else fcBufStr(b, "null"); }
static void auJsonRaw(FcBuf* b, const char* name, const char* value) { if (b->len && b->p[b->len - 1] != '{') fcBufChar(b, ','); fcBufFmt(b, "\"%s\":%s", name, value); }
static void auJsonBool(FcBuf* b, const char* name, bool v) { auJsonRaw(b, name, v ? "true" : "false"); }
static void auJsonInt(FcBuf* b, const char* name, long long v) { auJsonRaw(b, name, fcFmt(au.c, "%lld", v)); }
static void auJsonList(FcBuf* b, const char* name, const FcList* l) {
    int i;
    auJsonRaw(b, name, "[");
    for (i = 0; l && i < l->count; i++) { if (i) fcBufChar(b, ','); fjEscape(b, (const char*)l->items[i], true); }
    fcBufChar(b, ']');
}
static void auJsonAsk(FcBuf* b, const AuAsk* a) {
    fcBufChar(b, '{');
    auJsonStr(b, "target", a->target); auJsonStr(b, "mode", a->mode); auJsonStr(b, "engine", a->engine); auJsonStr(b, "toolchain", a->toolchain); auJsonStr(b, "output", a->output);
    auJsonList(b, "defines", a->defines); auJsonBool(b, "rebuild", a->rebuild); auJsonList(b, "folders", a->folders); auJsonBool(b, "clean", a->clean == 1); auJsonResources(b, a->resources);
    fcBufChar(b, '}');
}
/* the settings of a project file as names with dots (`signing.certificate`) */
static void auSettings(FcBuf* b, const FjValue* v, const char* prefix, int depth) {
    int i;
    for (i = 0; v && v->kind == FJK_OBJECT && i < v->names->count; i++) {
        const FjValue* x = (const FjValue*)v->items->items[i];
        const char* name = *prefix ? fcFmt(au.c, "%s.%s", prefix, (const char*)v->names->items[i]) : (const char*)v->names->items[i];
        if (x->kind == FJK_OBJECT) { if (depth < 8) auSettings(b, x, name, depth + 1); continue; }
        if (x->kind == FJK_NULL) continue;
        if (b->p[b->len - 1] != '{') fcBufChar(b, ',');
        fjEscape(b, name, true);
        fcBufChar(b, ':');
        if (x->kind == FJK_ARRAY) {
            FcList* parts = fcListNew(au.c);
            int k;
            for (k = 0; k < x->items->count; k++) if (((const FjValue*)x->items->items[k])->kind <= FJK_NUMBER && ((const FjValue*)x->items->items[k])->text) fcListAdd(au.c, parts, (void*)((const FjValue*)x->items->items[k])->text);
            fjEscape(b, fgJoin(au.c, parts, ";"), true);
        } else fjEscape(b, x->kind == FJK_TRUE ? "true" : x->kind == FJK_FALSE ? "false" : x->text, true);
    }
}
static void auJsonProject(FcBuf* b, PjLoaded* p) {
    FcCtx* c = au.c;
    const PjSettings* s = pjMergeSettings(c, p, au.w);
    size_t n = 0;
    uint8_t* bytes = fbReadFile(p->project->filePath, &n);
    FjError error;
    const FjValue* v = bytes ? fjParseStrict(c, bytes, n, &error) : NULL;
    fcBufChar(b, '{');
    auJsonStr(b, "file", p->project->filePath); auJsonStr(b, "name", p->project->name); auJsonStr(b, "tag", p->project->tag ? p->project->tag : "");
    auJsonStr(b, "type", p->project->type == PJ_LIBRARY ? "library" : "exe");
    auJsonStr(b, "version", s->version ? s->version : ""); auJsonStr(b, "description", s->description ? s->description : ""); auJsonStr(b, "author", s->author ? s->author : "");
    auJsonStr(b, "directory", p->project->directory);
    auJsonStr(b, "workDirectory", nbCombine(c, nbCombine(c, p->project->directory, "obj"), "automation"));
    auJsonRaw(b, "settings", "{");
    if (v && v->kind == FJK_OBJECT) auSettings(b, fjProp(v, "settings"), "", 0);
    fcBufChar(b, '}');
    fcBufChar(b, '}');
}
static void auJsonBuilt(FcBuf* b, const AuBuilt* r) {
    fcBufChar(b, '{');
    auJsonStr(b, "project", r->project->project->filePath); auJsonStr(b, "target", r->target); auJsonStr(b, "arch", r->arch); auJsonStr(b, "mode", r->mode); auJsonStr(b, "version", r->version ? r->version : ""); auJsonStr(b, "program", r->program);
    auJsonStr(b, "fileName", pjFileName(r->program)); auJsonStr(b, "folder", r->folder); auJsonBool(b, "upToDate", r->upToDate); auJsonInt(b, "warnings", r->warnings); auJsonInt(b, "duration", r->ms);
    if (r->published) { auJsonStr(b, "publishFolder", r->folders && r->folders->count > 0 ? (const char*)r->folders->items[0] : ""); auJsonList(b, "folders", r->folders); auJsonList(b, "files", r->files); }
    fcBufChar(b, '}');
}
/* the options of a call: `options` null - those of the caller of the script */
static const char* auAskOf(const AuCall* call, const FjValue* request, AuAsk* out) {
    const FjValue* v = fjProp(request, "options");
    const FjValue* l;
    int i;
    *out = auPlainAsk();
    if (!v || v->kind != FJK_OBJECT) { *out = call->ask; return NULL; }
#define AU_TEXT(name) (auText(v, name) && *auText(v, name) ? auText(v, name) : NULL)
    out->target = AU_TEXT("target"); out->mode = AU_TEXT("mode"); out->engine = AU_TEXT("engine"); out->toolchain = AU_TEXT("toolchain"); out->output = AU_TEXT("output");
#undef AU_TEXT
    if (out->mode && !pjIEq(out->mode, "debug") && !pjIEq(out->mode, "release") && !pjIEq(out->mode, "performance")) return fcFmt(au.c, "'%s' is no mode (debug, release, performance).", out->mode);
    if (out->engine && !pjIEq(out->engine, "vm") && !pjIEq(out->engine, "native")) return fcFmt(au.c, "'%s' is no engine (vm, native).", out->engine);
    if (out->engine) out->engine = pjLower(au.c, out->engine);
    if (out->output) out->output = pjFull(au.c, out->output, call->owner->directory);
    l = fjProp(v, "defines");
    out->defines = fcListNew(au.c);
    for (i = 0; l && l->kind == FJK_ARRAY && i < l->items->count; i++) {
        const char* d = ((const FjValue*)l->items->items[i])->text;
        if (!d || !tcIsSymbol(d)) return fcFmt(au.c, "'%s' is no symbol.", d ? d : "");
        fcListAdd(au.c, out->defines, (void*)d);
    }
    l = fjProp(v, "rebuild");
    out->rebuild = l && l->kind == FJK_TRUE;
    l = fjProp(v, "folders");
    if (l && l->kind == FJK_ARRAY && l->items->count > 0) {
        out->folders = fcListNew(au.c);
        for (i = 0; i < l->items->count; i++) { const char* f = ((const FjValue*)l->items->items[i])->text; if (f && *f) fcListAdd(au.c, out->folders, (void*)pjFull(au.c, f, au.consent->root)); }
    }
    l = fjProp(v, "clean");
    if (l && l->kind == FJK_TRUE) out->clean = 1;
    if (out->mode) out->mode = pjLower(au.c, out->mode);
    return auResourcesOf(call, v, &out->resources);
}
/* the project a call is about (NULL and no error: the solution) */
static const char* auProjectOf(const FjValue* request, PjLoaded** out) {
    const char* file = auText(request, "project");
    int i;
    *out = NULL;
    if (!file) return NULL;
    for (i = 0; i < au.consent->owners->count; i++) { AuOwner* a = (AuOwner*)au.consent->owners->items[i]; if (a->project && streq0(a->file, file)) { *out = a->project; return NULL; } }
    return fcFmt(au.c, "'%s' is no project of this solution.", file);
}
/* the folder of a step: relative targets lie in it */
static const char* auBase(AuCall* call, PjLoaded* p, bool publish, const char** error) {
    FcCtx* c = au.c;
    AuAsk ask = call->ask;
    PjPublishBuild* b;
    *error = NULL;
    if (!p) {
        FcList* order;
        int i;
        if (!publish) return nbCombine(c, au.consent->root, "out");
        order = pjBuildOrder(au.w);
        for (i = 0; i < order->count; i++) {
            PjLoaded* x = (PjLoaded*)order->items[i];
            if (x->project->type != PJ_EXE || !pjPublishes(x->project) || pjOwnTargets(x->project) || pjPublishRank(x->project) == 2) continue;
            if ((b = auPublishPlace(x, &ask, error)) == NULL) return NULL;
            return pjDefaultPublishTarget(c, x, au.w->solution ? au.w->solution->directory : NULL, pjPublishTag(c, b));
        }
        return nbCombine(c, au.consent->root, "pub");
    }
    if (call->owner->project != p) { ask = auPlainAsk(); ask.target = call->ask.target; ask.mode = call->ask.mode; ask.engine = call->ask.engine; ask.toolchain = call->ask.toolchain; ask.defines = call->ask.defines; }
    if (publish) {
        PjPublishOptions o;
        if (call->owner->project == p && call->publish && call->folders) return (const char*)call->folders->items[0];
        if ((b = auPublishPlace(p, &ask, error)) == NULL) return NULL;
        o = auPublishOptions(&ask);
        return (const char*)pjPublishFoldersOf(c, au.w, p, &o, b, NULL)->items[0];
    }
    if ((b = auStepPlace(p, &ask, error)) == NULL) return NULL;
    return auFolderOf(b);
}
static const char* auCallBase(AuCall* call, const char** error) {
    *error = NULL;
    if (!call->base) call->base = auBase(call, call->owner->project, call->publish, error);
    return call->base;
}
static bool auFileFacts(const char* path, long long* size, long long* modified, bool* hidden, bool* readOnly) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    *size = (long long)st.st_size; *modified = (long long)st.st_mtime;
#ifdef _WIN32
    { DWORD a = fwAttributes(path); *hidden = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_HIDDEN); *readOnly = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY); }
#else
    *hidden = pjFileName(path)[0] == '.'; *readOnly = (st.st_mode & 0222) == 0;
#endif
    return true;
}
static void auJsonFile(FcBuf* b, AuCall* call, const char* path, const char* relative) {
    long long size = 0, modified = 0;
    bool hidden = false, readOnly = false;
    const char* action = "ignore";
    int i;
    if (!auFileFacts(path, &size, &modified, &hidden, &readOnly)) return;
    for (i = 0; i < au.consent->owners->count; i++) {
        const AuOwner* a = (const AuOwner*)au.consent->owners->items[i];
        const char* rel;
        const PjItem* it;
        if (!a->project || !fcStartsWith(path, fcFmt(au.c, "%s/", a->directory))) continue;
        rel = path + strlen(a->directory) + 1;
        it = (const PjItem*)fcDictGet(a->project->folderMap->items, rel);
        if (it) action = pjActionNames[it->action];
    }
    if (b->p[b->len - 1] != '[') fcBufChar(b, ',');
    fcBufChar(b, '{');
    auJsonStr(b, "path", path); auJsonStr(b, "relative", relative); auJsonInt(b, "size", size); auJsonInt(b, "modified", modified);
    auJsonStr(b, "action", action); auJsonBool(b, "hidden", hidden); auJsonBool(b, "readOnly", readOnly);
    fcBufChar(b, '}');
    fcSetAdd(call->listed, path);
}
/* `Files(Source)` */
static const char* auCallFiles(AuCall* call, const FjValue* request, FcBuf* res) {
    FcCtx* c = au.c;
    PjLoaded* p;
    const char* source = auText(request, "source");
    const char* error = auProjectOf(request, &p);
    PjPublishBuild* b;
    AuAsk ask = call->ask;
    FcList* items;
    int wanted = 0, i;
    if (error) return error;
    if (!p) return "Files is a call of a project.";
    if (source) wanted = streq0(source, "Program") ? 1 << PJ_COPY_PROGRAM : streq0(source, "Libraries") ? 1 << PJ_COPY_LIBRARY : streq0(source, "AllBinaries") ? 1 << PJ_COPY_PROGRAM | 1 << PJ_COPY_LIBRARY
        : streq0(source, "Assets") ? 1 << PJ_COPY_ASSET : streq0(source, "Everything") ? 15 : 0;
    if (!wanted) return "Source is Program, Libraries, AllBinaries, Assets or Everything.";
    if (call->owner->project != p) { ask = auPlainAsk(); ask.target = call->ask.target; ask.mode = call->ask.mode; }
    else if (call->results->count > 0) {
        /* (what the script built last: it may have asked for another target) */
        const AuBuilt* last = (const AuBuilt*)call->results->items[call->results->count - 1];
        ask.target = last->target; ask.mode = last->mode;
        if (streq0(last->program, "")) ask = call->ask;
    }
    pjRefresh(c, p);
    if ((b = auStepPlace(p, &ask, &error)) == NULL) return error;
    if (wanted != 1 << PJ_COPY_ASSET && !nbFileExists(b->output) && !nbDirExists(b->output)) return fcFmt(c, "%s is not built: %s does not exist (Build comes first).", p->project->name, b->output);
    items = wanted == 1 << PJ_COPY_ASSET ? pjContentItemsOf(c, b->plan) : pjPublishItems(c, au.w, p, b, call->publish && pjIsInstallerOf(au.w, p), NULL);
    fcBufStr(res, "{\"files\":[");
    for (i = 0; i < items->count; i++) { const PjCopyItem* it = (const PjCopyItem*)items->items[i]; if (wanted & (1 << it->kind)) auJsonFile(res, call, it->source, it->relativePath); }
    fcBufStr(res, "]}");
    return NULL;
}
static void auListFolder(AuCall* call, FcBuf* res, const char* dir, const char* rel, bool recursive, int depth) {
    FcCtx* c = au.c;
    FcList* files = fcListNew(c);
    FcList* folders = fcListNew(c);
    int i;
    pjEnumerate(c, dir, files, folders);
    if (files->count > 1) qsort(files->items, (size_t)files->count, sizeof(void*), fcCmpOrdinal);
    if (folders->count > 1) qsort(folders->items, (size_t)folders->count, sizeof(void*), fcCmpOrdinal);
    for (i = 0; i < files->count; i++) {
        const char* f = nbCombine(c, dir, (const char*)files->items[i]);
        if (auIsLink(f) && auPathProblem(call, f, false)) continue;   /* (a link that leads out of the frame) */
        auJsonFile(res, call, f, *rel ? nbCombine(c, rel, (const char*)files->items[i]) : (const char*)files->items[i]);
    }
    for (i = 0; recursive && depth < 64 && i < folders->count; i++) {
        const char* f = nbCombine(c, dir, (const char*)folders->items[i]);
        if (auIsLink(f)) continue;   /* (not followed: it may lead back) */
        auListFolder(call, res, f, *rel ? nbCombine(c, rel, (const char*)folders->items[i]) : (const char*)folders->items[i], recursive, depth + 1);
    }
}
/* the files of a path: of a source (relative to the project) or of a target (relative to the folder of the step) */
static const char* auCallList(AuCall* call, const FjValue* request, FcBuf* res) {
    FcCtx* c = au.c;
    PjLoaded* p;
    const char* path = auText(request, "path");
    const char* error = auProjectOf(request, &p);
    const FjValue* v = fjProp(request, "recursive");
    const char* base;
    const char* full;
    bool target = fjProp(request, "target") && fjProp(request, "target")->kind == FJK_TRUE;
    if (error) return error;
    if (!path || !*path) return "a path is missing.";
    base = target ? auCallBase(call, &error) : p ? p->project->directory : au.consent->root;
    if (error) return error;
    full = pjTrimEndSep(c, pjFull(c, path, base));
    if ((error = auPathProblem(call, full, false)) != NULL) return error;
    fcBufStr(res, "{");
    auJsonStr(res, "path", full); auJsonBool(res, "folder", nbDirExists(full));
    fcBufStr(res, ",\"files\":[");
    if (nbDirExists(full)) auListFolder(call, res, full, "", !(v && v->kind == FJK_FALSE), 0);
    else if (nbFileExists(full)) auJsonFile(res, call, full, pjFileName(full));
    else if (!target) return fcFmt(c, "'%s' does not exist.", full);
    fcBufStr(res, "]}");
    return NULL;
}
static bool auIsRelative(const char* s) { return s && *s && !nbIsRooted(s) && !streq0(s, "..") && !fcStartsWith(s, "../") && !strstr(s, "/../") && !fcEndsWith(s, "/..") && !strchr(s, '\\') && !pjHasControl(s); }
static const char* auCallCopy(AuCall* call, const FjValue* request, FcBuf* res) {
    FcCtx* c = au.c;
    PjLoaded* p;
    const char* to = auText(request, "to");
    const FjValue* files = fjProp(request, "files");
    const char* error = auProjectOf(request, &p);
    const char* base;
    const char* folder;
    FcList* items = fcListNew(c);
    FcDict* checked = fcDictNew(c, FC_KEY_STR);
    PjCopyResult r;
    int i;
    if (error) return error;
    if (!to || !files || files->kind != FJK_ARRAY) return "the target of a copy is missing.";
    base = auCallBase(call, &error);
    if (error) return error;
    folder = pjTrimEndSep(c, pjFull(c, to, base));
    if ((error = auPathProblem(call, folder, true)) != NULL && !streq0(folder, au.consent->root)) return error;
    for (i = 0; i < files->items->count; i++) {
        const FjValue* f = (const FjValue*)files->items->items[i];
        const char* path = auText(f, "path");
        const char* rel = auText(f, "relative");
        PjCopyItem* item = (PjCopyItem*)fcAlloc(c, sizeof *item);
        const char* place;
        const char* dir;
        if (!path || !auIsRelative(rel)) return "a file of a copy has no path below its target.";
        path = pjFull(c, path, base);
        if (!fcDictHas(call->listed, path) && (error = auPathProblem(call, path, false)) != NULL) return error;
        place = pjFull(c, rel, folder);
        dir = fcDirectoryName(c, place);
        /* (a folder once; in one that is allowed only a protected name or a link is something else) */
        if (!fcDictHas(checked, dir)) { if ((error = auPathProblem(call, nbCombine(c, dir, "x"), true)) != NULL) return fgReplace(c, error, "/x'", "'"); fcSetAdd(checked, dir); }
        if ((error = auPathProblem(call, place, true)) != NULL) return error;
        item->source = path; item->relativePath = rel;
        fcListAdd(c, items, item);
    }
    if (au.run && call->owner->project && (error = pjPublishConflict(c, au.run, call->owner->project, items, folder)) != NULL) return error;
    r = pjContentCopyTo(c, items, folder);
    call->copied += r.copied->count;
    if (r.problems->count > 0) return fgJoin(c, r.problems, "\n");
    frLog(fcFmt(c, "%s: %d file%s copied%s", pjRelative(c, au.consent->root, folder), r.copied->count, r.copied->count == 1 ? "" : "s", r.upToDate > 0 ? fcFmt(c, ", %d up to date", r.upToDate) : ""));
    fcBufFmt(res, "{\"files\":%d,\"copied\":%d}", items->count, r.copied->count);
    return NULL;
}
/* `Delete`: `files` null - the path itself; else the files of it the script chose (relative to it) */
static const char* auCallDelete(AuCall* call, const FjValue* request, FcBuf* res) {
    FcCtx* c = au.c;
    PjLoaded* p;
    const char* path = auText(request, "path");
    const FjValue* files = fjProp(request, "files");
    const char* error = auProjectOf(request, &p);
    const char* base;
    const char* full;
    int i, n = 0;
    if (error) return error;
    if (!path || !*path) return "a path is missing.";
    base = auCallBase(call, &error);
    if (error) return error;
    full = pjTrimEndSep(c, pjFull(c, path, base));
    if (files && files->kind == FJK_ARRAY) {
        FcList* places = fcListNew(c);
        for (i = 0; i < files->items->count; i++) {
            const char* rel = ((const FjValue*)files->items->items[i])->text;
            const char* f;
            if (!auIsRelative(rel)) return "a file of a delete has no path below its folder.";
            f = nbFileExists(full) ? full : pjFull(c, rel, full);
            if ((error = auDeleteProblem(call, f)) != NULL) return error;
            fcListAdd(c, places, (void*)f);
        }
        for (i = 0; i < places->count; i++) { if (nbDirExists((const char*)places->items[i]) || unlink((const char*)places->items[i]) != 0) return fcFmt(c, "'%s' cannot be deleted.", (const char*)places->items[i]); n++; }
    } else if (nbFileExists(full) || nbDirExists(full) || auIsLink(full)) {
        if ((error = auDeleteProblem(call, full)) != NULL) return error;
        if (auIsLink(full) || !nbDirExists(full)) { if (unlink(full) != 0) return fcFmt(c, "'%s' cannot be deleted.", full); n = 1; }
        else {
            FcList* all = fcListNew(c);
            pkFilesBelow(c, full, all);
            n = all->count;
            nbDeleteTree(c, full);
            if (nbDirExists(full)) return fcFmt(c, "'%s' cannot be deleted.", full);
        }
    }
    fcBufFmt(res, "{\"files\":%d}", n);
    return NULL;
}
static const char* auCleanFolder(AuCall* call, const char* folder, const PjLoaded* own, int* n) {
    FcCtx* c = au.c;
    const char* error;
    if (!nbDirExists(folder)) return NULL;
    if (own && au.run) FC_DICT_EACH(au.run->files, e) {
        const PjPublished* f = (const PjPublished*)e->value;
        if (f->project != own && fcStartsWith((const char*)e->key, fcFmt(c, "%s/", folder))) { frLog(fcFmt(c, "%s is not emptied: %s has published into it.", folder, f->project->project->name)); return NULL; }
    }
    if ((error = auDeleteProblem(call, folder)) != NULL) return error;
    *n += pjEmptyFolder(c, folder);
    return NULL;
}
static const char* auCallClean(AuCall* call, const FjValue* request, FcBuf* res) {
    FcCtx* c = au.c;
    PjLoaded* p;
    const char* what = auText(request, "target");
    const char* error = auProjectOf(request, &p);
    bool publish = what && streq0(what, "Publish");
    int i, n = 0;
    if (error) return error;
    if (!p) {
        if (publish) error = auCleanFolder(call, nbCombine(c, au.consent->root, "pub"), NULL, &n);
        else for (i = 0; i < au.w->members->count && !error; i++) error = auCleanFolder(call, nbCombine(c, ((PjLoaded*)au.w->members->items[i])->project->directory, "out"), NULL, &n);
    } else if (publish) {
        const char* folder = auBase(call, p, true, &error);
        if (!error) error = auCleanFolder(call, folder, p, &n);
    } else error = auCleanFolder(call, nbCombine(c, p->project->directory, "out"), NULL, &n);
    if (error) return error;
    fcBufFmt(res, "{\"files\":%d}", n);
    return NULL;
}
/* an event of the report; `forge test --report json` writes its own report to stdout and the log of the scripts to stderr: these events go to the report, too */
static void auEmit(FcBuf* b) {
    FILE* plain = frPlain;
    if (plain && au.o && au.o->command == TC_TEST && au.o->report) frPlain = NULL;
    frEmit(b);
    frPlain = plain;
}
/* a secret nobody has given: a tool asks for it, keeps it (`forge trust <file> --secret <name>`) and builds again */
static void auSecretEvent(const AuCall* call, const char* name, const char* variable, const char* why) {
    FcBuf b;
    frFlushPending();
    frBegin(&b, "secret");
    frFieldStr(&b, "file", au.consent->file); frFieldStr(&b, "name", name); frFieldStr(&b, "variable", variable);
    frFieldStr(&b, "project", call->owner->name); frFieldOpt(&b, "why", why ? pjPrintable(au.c, why) : NULL);
    fcBufStr(&b, seIsEncrypted() ? ",\"encrypted\":true" : ",\"encrypted\":false");
    auEmit(&b);
}
static const char* auCallSecret(AuCall* call, const FjValue* request, FcBuf* res) {
    FcCtx* c = au.c;
    const char* name = auText(request, "name");
    const FjValue* required = fjProp(request, "required");
    const PjAutomation* a = call->owner->block;
    const char* value;
    const char* variable;
    size_t n = 0;
    bool listed = false;
    int i;
    if (!name || !*name) return "the secret has no name.";
    for (i = 0; a && i < a->needs->count; i++) { const PjNeed* n = (const PjNeed*)a->needs->items[i]; if (streq0(n->kind, "secrets") && pjIEq(n->value, name)) listed = true; }
    if (!listed) return fcFmt(c, "the secret \"%s\" - \"needs\" would have to list it: \"secrets\": [\"%s\"]", pjPrintable(c, name), pjPrintable(c, name));
    variable = pjSecretVariable(c, name);
    value = getenv(variable);
    if (value && *value) n = strlen(value);
    else value = seGet(c, au.consent->file, name, &n);
    if (!value || !n) {
        const char* why = NULL;
        if (required && required->kind == FJK_FALSE) { fcBufStr(res, "{\"value\":null}"); return NULL; }
        for (i = 0; i < a->needs->count; i++) { const PjNeed* x = (const PjNeed*)a->needs->items[i]; if (streq0(x->kind, "secrets") && pjIEq(x->value, name)) why = x->why; }
        value = NULL;
        if (frPlain && !au.o->report && isatty(0) && isatty(2)) {
            value = seRead(c, fcFmt(c, "%s%s needs the secret \"%s\"%s. It is kept for %s. Type it (not shown):", auPlainHint(c), call->script, pjPrintable(c, name), why ? fcFmt(c, " (%s)", pjPrintable(c, why)) : "", pjFileName(au.consent->file)), &n);
            if (value && auKeepSecret(c, au.consent->file, name, value, n, false) == SE_FAILED) fprintf(stderr, "warning: the secret cannot be written: the next build asks again.\n");
        } else auSecretEvent(call, name, variable, why);
        if (!value) return fcFmt(c, "The secret \"%s\" is not there: `forge trust %s --secret %s` keeps it for the scripts of this solution, or set the environment variable %s before forge starts.",
            name, pjFileName(au.consent->file), name, variable);
    }
    value = auFromUtf8(c, value, n);
    fcListAdd(c, call->secrets, (void*)value);
    fcBufStr(res, "{");
    auJsonStr(res, "value", value);
    fcBufChar(res, '}');
    return NULL;
}
static void auCallInfo(AuCall* call, FcBuf* res) {
    FcCtx* c = au.c;
    const PjSolution* s = au.w->solution;
    FcList* order = pjBuildOrder(au.w);
    AuAsk publish = call->ask;
    int i;
    fcBufChar(res, '{');
    auJsonStr(res, "step", au.publishing ? "Publish" : "Build");
    auJsonStr(res, "project", call->owner->project ? call->owner->file : NULL);
    auJsonRaw(res, "solution", "{");
    auJsonStr(res, "file", au.consent->file); auJsonStr(res, "name", au.consent->name); auJsonStr(res, "directory", au.consent->root);
    {
        const char* version = s ? s->settings ? s->settings->version : NULL : au.w->members->count > 0 ? pjMergeSettings(c, (PjLoaded*)au.w->members->items[0], au.w)->version : NULL;
        auJsonStr(res, "version", version ? version : "");
    }
    fcBufChar(res, '}');
    auJsonRaw(res, "projects", "[");
    for (i = 0; i < order->count; i++) { if (i) fcBufChar(res, ','); auJsonProject(res, (PjLoaded*)order->items[i]); }
    for (i = 0; i < au.consent->owners->count; i++) {
        AuOwner* a = (AuOwner*)au.consent->owners->items[i];
        if (!a->project || pjInList(order, a->project)) continue;
        if (res->p[res->len - 1] != '[') fcBufChar(res, ',');
        auJsonProject(res, a->project);
    }
    fcBufChar(res, ']');
    auJsonInt(res, "members", order->count);
    auJsonRaw(res, "options", ""); auJsonAsk(res, &call->ask);
    if (call->folders) publish.folders = call->folders;
    auJsonRaw(res, "publishOptions", ""); auJsonAsk(res, &publish);
    fcBufChar(res, '}');
}
/* one call; NULL: good (`res` has the result), else what is wrong */
static const char* auHandle(AuCall* call, const FjValue* v, FcBuf* res) {
    FcCtx* c = au.c;
    const char* what = auText(v, "call");
    const char* error = NULL;
    PjLoaded* p = NULL;
    AuAsk ask;
    int i;
    if (!what) return "a call without a name.";
    if (streq0(what, "info")) { auCallInfo(call, res); return NULL; }
    if (streq0(what, "files")) return auCallFiles(call, v, res);
    if (streq0(what, "list")) return auCallList(call, v, res);
    if (streq0(what, "secret")) return auCallSecret(call, v, res);
    if (streq0(what, "fail")) { const char* text = auText(v, "text"); call->failure = auMasked(call, text ? text : "the script failed"); return NULL; }
    if (streq0(what, "warn")) {
        FcDiagnostic d;
        const char* text = auText(v, "text");
        memset(&d, 0, sizeof d);
        d.message = auMasked(call, text ? text : ""); d.severity = FC_SEV_WARNING; d.code = ""; d.file = call->entry;
        frDiagnostic(&d);
        return NULL;
    }
    if (streq0(what, "progress")) {
        const FjValue* done = fjProp(v, "done");
        const FjValue* total = fjProp(v, "total");
        frFlushPending();
        frProgress(7, auMasked(call, auText(v, "text") ? auText(v, "text") : ""), done && done->text ? atoi(done->text) : 0, total && total->text ? atoi(total->text) : 0);
        return NULL;
    }
    if (streq0(what, "directory")) {
        const char* kind = auText(v, "kind");
        const char* r;
        if ((error = auProjectOf(v, &p)) != NULL) return error;
        r = kind && streq0(kind, "target") ? auCallBase(call, &error) : auBase(call, p, kind && streq0(kind, "publish"), &error);
        if (error) return error;
        fcBufChar(res, '{'); auJsonStr(res, "path", r); fcBufChar(res, '}');
        return NULL;
    }
    if (streq0(what, "copy") || streq0(what, "delete") || streq0(what, "clean")) {
        /* (the folder of the step first: finding it may take a compile, for which the script need not wait stopped) */
        (void)auCallBase(call, &error);
        if (error) return error;
        auHold(call);
        error = streq0(what, "copy") ? auCallCopy(call, v, res) : streq0(what, "delete") ? auCallDelete(call, v, res) : auCallClean(call, v, res);
        auGoOn(call);
        return error;
    }
    if (streq0(what, "build") || streq0(what, "publish")) {
        FcList* out = fcListNew(c);
        bool publish = streq0(what, "publish");
        if ((error = auProjectOf(v, &p)) != NULL) return error;
        if ((error = auAskOf(call, v, &ask)) != NULL) return error;
        if (!publish) { ask.folders = NULL; ask.clean = -1; }
        if (!p && ask.resources) return "Resources are for the build of one project (Project.Build), not of a solution.";
        if (p != call->owner->project && !(fjProp(v, "options") && fjProp(v, "options")->kind == FJK_OBJECT)) ask.resources = NULL;
        if (p != call->owner->project) { ask.output = fjProp(v, "options") && fjProp(v, "options")->kind == FJK_OBJECT ? ask.output : NULL; ask.folders = fjProp(v, "options") && fjProp(v, "options")->kind == FJK_OBJECT ? ask.folders : NULL; }
        /* (it stands still until this is done: its other threads could put a link where forge is about to write) */
        auHold(call);
        error = p ? publish ? auPublish(p, &ask, out) : auBuild(p, &ask, p == call->owner->project && call->asRef && !call->publish, out, NULL) : publish ? auSolutionPublish(&ask, out) : auSolutionBuild(&ask, out);
        auGoOn(call);
        if (error) return error;
        if (p == call->owner->project) for (i = 0; i < out->count; i++) fcListAdd(c, call->results, out->items[i]);
        if (p && p == call->owner->project && out->count > 0 && !call->publish && !publish) call->base = ((AuBuilt*)out->items[out->count - 1])->folder;
        if (!p && publish && call->publish) for (i = 0; i < out->count; i++) { const AuBuilt* r = (const AuBuilt*)out->items[i]; if (r->folders && r->folders->count > 0 && r->project->project->type == PJ_EXE && !pjOwnTargets(r->project->project) && pjPublishRank(r->project->project) < 2) { call->base = (const char*)r->folders->items[0]; break; } }
        fcBufStr(res, "{\"results\":[");
        for (i = 0; i < out->count; i++) { if (i) fcBufChar(res, ','); auJsonBuilt(res, (const AuBuilt*)out->items[i]); }
        fcBufStr(res, "]}");
        return NULL;
    }
    return fcFmt(c, "forge knows no call '%s' (the package automation is newer than forge).", pjPrintable(c, what));
}
/* a request of the script and its answer. A cancelled build comes back here (frCancelJump): the script is told, its `finally` runs */
static void auRequest(AuCall* call, const char* bytes, size_t n) {
    FcCtx* c = au.c;
    FcTry* tries = c->tryTop;
    jmp_buf outer;
    void (*report)(const FcDiagnostic*) = fcOnReport;
    void (*monitor)(int, const char*, int, int) = fcMonitorStepHook;
    void (*line)(const char*, size_t) = nbMonitorLine;
    void (*warning)(const FcDiagnostic*) = pjOnWarning;
    PjPublishRun* run = au.run;
    bool publishing = au.publishing, armed = frCancelArmed;
    PjLoaded* skip = au.skipPublish;
    const char* volatile error = NULL;
    volatile bool cancelled = false;
    char* project = frProject ? strdup(frProject) : NULL;
    FcBuf* log = pjMonitorOut;
    FcBuf* res = (FcBuf*)fcAlloc(c, sizeof *res);
    FcBuf answer = {0}, utf8 = {0};
    fcBufStr(res, "");
    memcpy(&outer, &frCancelJump, sizeof outer);
    if (frCancel) cancelled = true;
    else if (setjmp(frCancelJump) == 0) {
        frCancelArmed = true;
        FC_TRY(c) {
            FC_TRY(c) {
                FjError bad;
                const FjValue* v = fjParseStrict(c, (const unsigned char*)bytes, n, &bad);
                error = !v || v->kind != FJK_OBJECT ? "a call that is no JSON object." : auHandle(call, v, res);
            } FC_CATCH(c) {
                FrOutcome o = frCaught(c);
                error = o.error ? o.error : "it failed";
            } FC_END_TRY;
        } FC_CATCH(c) {
            const char* m = c->err.message ? c->err.message : "?";
            error = fcStartsWith(m, "failed: ") ? m + 8 : fcFmt(c, "internal: %s", m);
        } FC_END_TRY;
    } else {
        cancelled = true;
        c->tryTop = tries;
        au.top = call;
        fcOnReport = report; fcMonitorStepHook = monitor; nbMonitorLine = line; pjOnWarning = warning; pjMonitorOut = log;
        au.bytecodeNow = false;
    }
    auGoOn(call);
    memcpy(&frCancelJump, &outer, sizeof outer);
    frCancelArmed = armed;
    au.run = run; au.publishing = publishing; au.skipPublish = skip;
    frSetProject(project);
    free(project);
    if (frCancel) cancelled = true;
    fcBufStr(&answer, "");
    if (cancelled) fcBufStr(&answer, "{\"error\":\"The build was cancelled.\",\"kind\":\"cancelled\"}");
    else if (error) {
        bool denied = strstr(error, "\"needs\" would have to list it") != NULL;
        fcBufChar(&answer, '{'); auJsonStr(&answer, "error", auMasked(call, error)); auJsonStr(&answer, "kind", denied ? "denied" : "failed"); fcBufChar(&answer, '}');
    }
    else fcBufFmt(&answer, "{\"result\":%s}", res->len ? res->p : "null");
    fcBufStr(&utf8, "");
    fcOut8(&utf8, answer.p);
    fcBufChar(&utf8, '\n');
    auAnswer(call, utf8.p, utf8.len);
    fcBufFree(&answer); fcBufFree(&utf8); fcBufFree(res);
}
/* the output of a script as it comes: lines of the log, and the calls behind the mark (`call` may write on a line that is not finished) */
static void auTake(AuCall* call, FcBuf* held, const char* buf, size_t n, bool error) {
    size_t mark = strlen(call->mark), from = 0, i;
    fcBufPut(held, buf, n);
    for (i = held->len - n; i < held->len; i++) {
        const char* line;
        size_t len, k;
        if (held->p[i] != '\n') continue;
        line = held->p + from; len = i - from;
        for (k = 0; !error && k + mark <= len; k++) if (line[k] == call->mark[0] && memcmp(line + k, call->mark, mark) == 0) break;
        if (error || k + mark > len) auSayLine(call, line, len, error);
        else {
            char* request = (char*)malloc(len - k - mark + 1);
            if (!request) fbOutOfMemory();
            memcpy(request, line + k + mark, len - k - mark);
            request[len - k - mark] = 0;
            if (k > 0) auSayLine(call, line, k, false);
            auRequest(call, request, len - k - mark);
            free(request);
        }
        from = i + 1;
    }
    if (from > 0) { memmove(held->p, held->p + from, held->len - from); held->len -= from; held->p[held->len] = 0; }
}
static void auEvent(const char* state, const AuCall* call, int ok) {
    FcBuf b;
    char* script = frScript;
    frFlushPending();
    frScript = NULL;
    frBegin(&b, "script");
    frFieldStr(&b, "state", state);
    frFieldStr(&b, "project", call->owner->name);
    frFieldStr(&b, "file", call->entry);
    if (ok >= 0) frFieldBool(&b, "ok", ok != 0);
    frEmit(&b);
    frScript = script;
}
/* are the scripts still those that were confirmed? A script that ran before may write the sources of a library that this one uses, and this one may be allowed more */
static const char* auStillConfirmed(void) {
    const AuConsent* now;
    if (!au.ran || au.consent->needs->count == 0 || streq0(au.consent->level, "own") || (au.o->trust && pjIEq(au.o->trust, "all"))) return NULL;
    now = auConsentOf(au.c, au.o, pjWorkspaceOpen(au.c, au.consent->file), au.consent->file);
    if (streq0(now->hash, au.consent->hash)) return NULL;
    au.exit = 2;
    return "a script of this build has changed the scripts or what they use: they are not the confirmed ones any more. Build again, forge then asks for them.";
}
/* runs a script to its end; NULL: good, else what went wrong. `ran`: what it did (also of one that failed) */
static const char* auRunScript(AuOwner* a, bool publish, bool asRef, const AuAsk* ask, FcList* folders, AuCall** ran) {
    FcCtx* c = au.c;
    AuCall* call = (AuCall*)fcAlloc(c, sizeof *call);
    const char* entry = publish ? a->s.publish : a->s.build;
    char* before = frScript;
    FrOutcome bad;
    AuProgram* program;
    const char* vm;
    const char* folder;
    const char* frame;
    const char* why = NULL;
    const char* error;
    FcBuf out = {0}, err = {0};
    int64_t deadline = 0;
    bool more = true, sent = false;
    *ran = call;
    call->up = au.top; call->owner = a; call->publish = publish; call->asRef = asRef; call->ask = *ask; call->folders = folders;
    call->entry = entry;
    call->script = pjRelative(c, au.consent->root, entry);
    call->results = fcListNew(c); call->secrets = fcListNew(c); call->listed = fcDictNew(c, FC_KEY_STR);
    if (folders) call->base = (const char*)folders->items[0];
    frFlushPending();
    if ((error = auStillConfirmed()) != NULL) return error;
    program = auCompile(a, entry, &bad);
    if (!program) { au.exit = bad.exit; return bad.error ? bad.error : "the script does not compile"; }
    vm = nvLocate(c, 64, 64, NULL, &error);
    if (!vm) return error;
    folder = trTempFolder(c, "fire-script-");
    call->temp = nbCombine(c, folder, "temp");
    nbMkdirs(c, call->temp);
    call->mark = fcFmt(c, "\x01" "fire-script-%s:", nbGuid(c));
    frame = auFrame(a, program, folder, call->temp);
    if (!frame) { trRemoveTree(folder); au.exit = 2; return "a path of the project has a line break or a control character: its scripts do not run."; }
    auEvent("start", call, -1);
    if (frPlain) frLog(fcFmt(c, "------ %s: %s ------", a->name, call->script));
    if (!auSpawn(call, vm, frame, program)) { trRemoveTree(folder); auEvent("end", call, 0); return "the script cannot be started."; }
    au.top = call;
    au.ran = true;
    frScript = strdup(call->script);
    fcBufStr(&out, ""); fcBufStr(&err, "");
    while (more) {
        char* buf = (char*)malloc(65536);
        bool o = false, e = false, ended = call->ended;
        long n;
        if (!buf) fbOutOfMemory();
        more = auWaitPipes(call, &o, &e);
        if (o && (n = auReadPipe(&call->out, buf, 65536)) > 0) auTake(call, &out, buf, (size_t)n, false);   /* (first: an exception comes after what was printed) */
        if (e && (n = auReadPipe(&call->err, buf, 65536)) > 0) auTake(call, &err, buf, (size_t)n, true);
        free(buf);
        if (ended && !o && !e) break;   /* (what it started may hold the pipes open) */
        auCheckEnd(call);
        if (frCancel && !call->ended) {
            if (!deadline) deadline = auNow() + 5000;
            else if (auNow() > deadline && !sent) { sent = true; auKill(call); }
        }
    }
    if (err.len) auSayLine(call, err.p, err.len, true);
    if (out.len) auSayLine(call, out.p, out.len, false);
    fcBufFree(&out); fcBufFree(&err);
    auCloseProcess(call);
    trRemoveTree(folder);
    au.top = call->up;
    free(frScript);
    frScript = before;
    if (call->failure) why = call->failure;
    else if (call->code != 0) why = call->lastError ? call->lastError : fcFmt(c, "the script ended with exit code %d", call->code);
    auEvent("end", call, why == NULL && !frCancel);
    if (frCancel) { frCancelArmed = true; frCheckpoint(); }
    /* (it may have written sources) */
    if (a->project) pjRefresh(c, a->project);
    if (!why) return NULL;
    au.exit = 1;
    if (!call->failure && call->errorLine > 0) {
        if (!frPlain) {   /* (a place to jump to; the log has it as text) */
            FcDiagnostic d;
            memset(&d, 0, sizeof d);
            d.message = why; d.severity = FC_SEV_ERROR; d.code = ""; d.file = entry; d.line = call->errorLine;
            frDiagnostic(&d);
        }
        return fcFmt(c, "%s:%d: %s", call->script, call->errorLine, why);
    }
    return fcFmt(c, "%s: %s", call->script, why);
}

/* ---- the question before the first script ---- */
static void auConsentEvent(const AuConsent* a, bool required) {
    FcCtx* c = au.c;
    FcBuf b;
    int i;
    frFlushPending();
    frBegin(&b, "consent");
    frFieldBool(&b, "required", required);
    frFieldStr(&b, "file", a->file); frFieldStr(&b, "name", pjPrintable(c, a->name)); frFieldStr(&b, "publisher", a->level); frFieldOpt(&b, "origin", a->origin ? pjPrintable(c, a->origin) : NULL); frFieldOpt(&b, "from", a->origin ? auPublisherOf(c, a->origin) : NULL);
    frFieldStr(&b, "hash", a->hash); frFieldBool(&b, "changed", a->changed);
    fcBufStr(&b, ",\"scripts\":[");
    for (i = 0; i < a->owners->count; i++) {
        const AuOwner* x = (const AuOwner*)a->owners->items[i];
        if (x->s.build) { if (b.p[b.len - 1] != '[') fcBufChar(&b, ','); fjEscape(&b, x->s.build, true); }
        if (x->s.publish) { if (b.p[b.len - 1] != '[') fcBufChar(&b, ','); fjEscape(&b, x->s.publish, true); }
    }
    fcBufStr(&b, "],\"needs\":[");
    for (i = 0; i < a->open->count; i++) {
        const AuNeed* n = (const AuNeed*)a->open->items[i];
        if (i) fcBufChar(&b, ',');
        fcBufStr(&b, "{\"kind\":"); fjEscape(&b, n->kind, true);
        frFieldStr(&b, "name", pjPrintable(c, n->value)); frFieldStr(&b, "project", pjPrintable(c, n->owner)); frFieldOpt(&b, "why", n->why ? pjPrintable(c, n->why) : NULL); frFieldOpt(&b, "path", n->resolved ? pjPrintable(c, n->resolved) : NULL); frFieldOpt(&b, "risk", n->risk); frFieldOpt(&b, "toolchain", n->toolchain);
        frFieldStr(&b, "text", auNeedText(c, n));
        fcBufChar(&b, '}');
    }
    fcBufChar(&b, ']');
    auEmit(&b);
}
/* may the scripts run? NULL: yes; else why not (exit 2) */
static const char* auMayRun(void) {
    FcCtx* c = au.c;
    AuConsent* a = au.consent;
    const char* trust = au.o->trust;
    bool all = trust && pjIEq(trust, "all"), matches = trust && !all && pjIEq(trust, a->hash);
    FcList* problems = fcListNew(c);
    int i, k;
    const char* name = auNamesProblem(c, a);
    if (name) return name;
    for (i = 0; i < a->owners->count; i++) {
        const AuOwner* x = (const AuOwner*)a->owners->items[i];
        FcList* own = fcListNew(c);
        pjAutomationValidate(c, x->block, own);
        for (k = 0; k < x->s.problems->count; k++) fcListAdd(c, own, x->s.problems->items[k]);
        for (k = 0; k < own->count; k++) fcListAdd(c, problems, (void*)pjPrintable(c, fcFmt(c, "%s: %s", x->rel, (const char*)own->items[k])));
    }
    for (i = 0; i < a->needs->count; i++) {   /* (in two projects: the one would read the secret of the other) */
        const AuNeed* n = (const AuNeed*)a->needs->items[i];
        for (k = 0; k < i && streq0(n->kind, "secrets"); k++) {
            const AuNeed* m = (const AuNeed*)a->needs->items[k];
            if (!streq0(m->kind, "secrets") || streq0(m->owner, n->owner) || pjIEq(m->value, n->value) || !streq0(pjSecretVariable(c, m->value), pjSecretVariable(c, n->value))) continue;
            fcListAdd(c, problems, (void*)pjPrintable(c, fcFmt(c, "automation.needs.secrets: '%s' of %s and '%s' of %s are the same variable, %s: name one of them differently.", m->value, m->owner, n->value, n->owner, pjSecretVariable(c, n->value))));
        }
    }
    if (problems->count > 0) return fgJoin(c, problems, "\n");
    if (trust && !all && !matches) return fcFmt(c, "--trust: the scripts of %s have the hash %s now, not %s. Look at what has changed; `forge trust --show %s` shows them.", a->name, a->hash, pjPrintable(c, trust), pjFileName(a->file));
    if (auElevated() && !matches)
        return fcFmt(c, "The scripts of %s do not run: forge has the rights of an administrator, and they would have them too. Run it as a normal user, with --no-scripts, or with --trust <hash> for exactly these scripts (`forge trust --show %s` shows the hash).", a->name, pjFileName(a->file));
    if (all || matches || streq0(a->level, "own")) return NULL;
    if (a->open->count > 0) {
        FcBuf b = {0};
        auConsentEvent(a, true);
        fcBufStr(&b, "");
        fcBufFmt(&b, "%s Its scripts may read and write in its folder. %s they want to:", auWhoText(c, a), a->changed ? "They have changed, and" : "Beyond that");
        for (i = 0; i < a->open->count; i++) { const AuNeed* n = (const AuNeed*)a->open->items[i]; fcBufFmt(&b, "\n  %s: %s", pjPrintable(c, n->owner), auNeedText(c, n)); }
        if (frPlain && !au.o->report && isatty(0) && isatty(2)) {
            FcBuf u = {0};
            fcBufStr(&u, "");
            fcOut8(&u, b.p);
            fprintf(stderr, "%s\n", u.p);
            fcBufFree(&u);
            if (auAsk("May they?")) { if (!auConfirm(c, a)) fprintf(stderr, "warning: trust.json cannot be written: the next build asks again.\n"); fcBufFree(&b); return NULL; }
            fcBufFree(&b);
            return "Not confirmed: nothing was built. (--no-scripts builds without them.)";
        }
        fcBufFmt(&b, "\nConfirm it with `forge trust %s`, or build without them: --no-scripts.", pjFileName(a->file));
        return fcBufDone(c, &b);
    }
    if (!a->warned) {
        if (streq0(a->level, "unknown")) {
            auConsentEvent(a, false);
            if (frPlain && !au.o->report) fprintf(stderr, "warning: %s Scripts of it run now; they may read and write in its folder, nothing else.\n", auWhoText(c, a));
        }
    } else if (a->changed) frLog(fcFmt(c, "The scripts of %s have changed since the last time.", a->name));
    /* (a report is read by a program: it says with `forge trust` that the user has seen the warning) */
    if (frPlain && !au.o->report && (!a->entry || !a->entry->warned || !a->entry->hash || a->changed)) auConfirm(c, a);
    return NULL;
}
/* a project without scripts (`bytecode` and `build` with --report json: a tool may start what it has built): whose program starts here, once nobody has said that it is known */
static void auSayUnknown(FcCtx* c, const TcOptions* o) {
    AuTrust* t;
    AuTrusted* e;
    AuConsent a;
    const char* file;
    const char* level;
    if (o->files->count != 1 || !tcIsProjectFile((const char*)o->files->items[0]) || o->trust) return;
    file = pjFull(c, (const char*)o->files->items[0], ".");
    t = auTrustLoad(c);
    e = auTrustedOf(c, t, file, false);
    level = auLevelOf(c, t, file, e);
    if (!streq0(level, "unknown") || (e && e->warned) || (auSolutionOf(c, t, file) && auSolutionOf(c, t, file)->warned)) return;
    memset(&a, 0, sizeof a);
    a.file = file; a.root = fcDirectoryName(c, file); a.name = pjStem(c, file); a.owners = fcListNew(c); a.open = fcListNew(c); a.hash = ""; a.level = level; a.origin = auOriginOf(c, t, file, e); a.entry = e;
    au.c = c;
    auConsentEvent(&a, false);
}

/* ---- the commands ---- */
/* the workspace of the command with its scripts; NULL: they may run */
static const char* auBegin(FcCtx* c, const TcOptions* o, PjWorkspace* w, const char* prelude, const char* storeRoot, PjOut* po) {
    const char* error;
    au.c = c; au.o = o; au.prelude = prelude; au.storeRoot = storeRoot; au.po = po; au.w = w;
    au.done = fcDictNew(c, FC_KEY_STR);
    auStepResources(NULL, NULL);
    au.exit = 1;
    au.consent = auConsentOf(c, o, w, (const char*)o->files->items[0]);
    au.ask = auPlainAsk();
    au.ask.target = o->targetName; au.ask.mode = auMode(o->mode); au.ask.engine = o->engine; au.ask.toolchain = o->toolchainName; au.ask.defines = o->defines;
    if (o->command == TC_BUILD) au.ask.output = o->output;
    if ((error = auMayRun()) != NULL) { au.exit = 2; return error; }
    pjPublishScriptHook = auPublishScriptHook; pjPublishBuildHook = auPublishBuildHook;
    pjPublishPlanHook = tcPublishPlanHook; pjPublishHookState = o;
    au.ready = true;
    return NULL;
}
static FrOutcome auOutcome(const char* error, const FcList* results) {
    const char* summary = NULL;
    int code = au.exit;
    if (!error) { if (results && results->count > 0) summary = ((const AuBuilt*)results->items[results->count - 1])->program; return frOutcome(0, summary, NULL); }
    au.exit = 1;
    if (au.said && streq0(au.said, error)) return frOutcome(code, NULL, error);
    return frFailure(au.c, code, error);
}
/* `forge build` (frBuildProject) */
static FrOutcome auCommandBuild(FcCtx* c, const TcOptions* o, PjWorkspace* w, const char* prelude, const char* storeRoot, PjOut* po) {
    const char* error = auBegin(c, o, w, prelude, storeRoot, po);
    FcList* out = fcListNew(c);
    if (error) return auOutcome(error, NULL);
    if (o->all) {
        AuOwner* a = auOwnerOf(NULL);
        if (!a || !a->s.build) return frBuildAll(c, o, w, prelude, storeRoot, po);
        return auOutcome(auSolutionBuild(&au.ask, out), NULL);
    }
    return auOutcome(auBuild(pjSelectProject(w, o->projectName), &au.ask, false, out, NULL), out);
}
/* one project of `build --all`: its script and those of its libraries. `handled`: it is built (or failed: the result) */
static const char* auBuildMember(PjLoaded* p, const TcOptions* o, bool* handled) {
    AuOwner* a = auOwnerOf(p);
    AuAsk ask = auPlainAsk();
    ask.target = o->targetName; ask.mode = auMode(o->mode); ask.engine = o->engine; ask.toolchain = o->toolchainName; ask.defines = o->defines;
    if (a && a->s.build) { *handled = true; return auBuild(p, &ask, p->project->type == PJ_LIBRARY, fcListNew(au.c), NULL); }
    return auRefs(p, &ask);
}
/* the scripts before `run`, `test`, `bytecode`. NULL: good */
static const char* auBefore(PjWorkspace* w) {
    FcCtx* c = au.c;
    const char* error;
    int i;
    au.selected = au.o->command == TC_TEST && !au.o->projectName && w->solution ? NULL : pjSelectProject(w, au.o->projectName);
    for (i = 0; i < w->members->count; i++) {
        PjLoaded* p = au.selected ? au.selected : (PjLoaded*)w->members->items[i];
        AuOwner* a = auOwnerOf(p);
        error = a && a->s.build ? auBuild(p, &au.ask, false, fcListNew(c), NULL) : auRefs(p, &au.ask);
        if (error || au.selected) return error;
    }
    return NULL;
}
static FrOutcome auCommandBytecode(FcCtx* c, const TcOptions* o, const char* prelude, const char* storeRoot, PjOut* po) {
    PjWorkspace* w = pjWorkspaceOpen(c, (const char*)o->files->items[0]);
    const char* error = auBegin(c, o, w, prelude, storeRoot, po);
    if (!error) error = auBefore(w);
    if (error) return auOutcome(error, NULL);
    if (au.bytecodeDone) return au.bytecode;
    au.bytecodeNow = true;
    return frBytecode(c, o, prelude, storeRoot);
}
static bool auActive(void) { return au.on; }
/* `forge publish` of a workspace with scripts. `handled`: the script of the solution did it; else frPublish goes on, with the hooks for the projects */
static FrOutcome auCommandPublish(FcCtx* c, const TcOptions* o, PjWorkspace* w, const char* prelude, const char* storeRoot, PjOut* po, bool* handled) {
    const char* error = auBegin(c, o, w, prelude, storeRoot, po);
    AuOwner* a;
    *handled = true;
    if (error) return auOutcome(error, NULL);
    pjProcessIntWidth = o->intWidth;
    au.publishing = true;
    au.ask.mode = o->mode >= 0 ? au.ask.mode : NULL;
    a = o->projectName ? NULL : auOwnerOf(NULL);
    if (a && a->s.publish) return auOutcome(auSolutionPublish(&au.ask, fcListNew(c)), NULL);
    *handled = false;
    return frOutcome(0, NULL, NULL);
}
/* has a script anything to do with this command? */
static bool auConcerns(FcCtx* c, const TcOptions* o) {
    const char* file = (const char*)o->files->items[0];
    const char* off = getenv("FIRE_SCRIPTS");
    volatile bool found = false;
    if (o->noScripts || o->checkOnly || (off && (pjIEq(off, "off") || streq0(off, "0")))) return false;
    FC_TRY(c) {
        PjWorkspace* w = pjWorkspaceOpen(c, file);
        FcList* projects = fcListNew(c);
        bool publish = o->command == TC_PUBLISH, whole = !o->projectName && (publish || o->all || (o->command == TC_TEST && w->solution));
        int i, k;
        if (whole) {
            for (i = 0; i < w->members->count; i++) auClosure(w, (PjLoaded*)w->members->items[i], projects);
            if (w->solution) {
                PjScripts s = pjScriptsOf(c, w->solution->directory, w->solution->automation, pjSolutionItems(w, NULL, NULL));
                if ((o->command == TC_BUILD && s.build) || (publish && s.publish) || s.problems->count > 0) found = true;
            }
        } else auClosure(w, pjSelectProject(w, o->projectName), projects);
        for (i = 0; i < projects->count && !found; i++) {
            const PjLoaded* p = (const PjLoaded*)projects->items[i];
            PjScripts s = pjScriptsOf(c, p->project->directory, p->project->automation, p->items);
            FcList* problems = fcListNew(c);
            pjAutomationValidate(c, p->project->automation, problems);
            for (k = 0; k < problems->count; k++) fcListAdd(c, s.problems, problems->items[k]);
            if (s.build || (publish && s.publish) || s.problems->count > 0) found = true;
        }
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_INTERNAL && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
        found = false;   /* (the command says what is wrong) */
    } FC_END_TRY;
    return found;
}
/* build, publish, run, test and bytecode of a project with scripts; -1: no script has to do with it (or, for run and test: the scripts have run, the rest is as ever) */
static int auMain(int argc, char** argv, const char* prelude, const char* storeRoot) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    TcOptions* o;
    volatile int result = -1;
    PjOut po;
    FcBuf ignored = {0};
    int i;
    bool file = false;
    if (argc < 3 || !(fcAsciiIEq(argv[1], "build") || fcAsciiIEq(argv[1], "publish") || fcAsciiIEq(argv[1], "run") || fcAsciiIEq(argv[1], "test") || fcAsciiIEq(argv[1], "bytecode"))) return -1;
    for (i = 2; i < argc && !streq0(argv[i], "--"); i++) if (pjIsProjectFile(argv[i])) file = true;
    if (!file) return -1;
    fcCtxInit(c);
    o = tcParse(c, argc, argv);
    if (o->error || o->files->count != 1 || !tcIsProjectFile((const char*)o->files->items[0]) || !nbFileExists((const char*)o->files->items[0]) || !auConcerns(c, o)) { fcCtxFree(c); return -1; }
    au.on = true;
    if (o->command != TC_RUN && o->command != TC_TEST) {
        fcCtxFree(c);
        if (!tcWantsReport(argc, argv)) frPlain = stdout;
        return tcReportMain(argc, argv, prelude, storeRoot);
    }
    /* run, test: the scripts first; their log goes to stderr, stdout is the program's */
    frPlain = stderr;
    nsEnsureInstalled(prelude, storeRoot, stderr);
    fcBufStr(&ignored, "");
    po.c = c; po.seen = fcListNew(c); po.err = &ignored;
    frListen();
    pjMonitorOut = &frPending;
    fcOnReport = frOnReportHook;
    pjOnWarning = frOnReportHook;
    nbMonitorLine = frMonitorLine;
    fcMonitorStepHook = frStepHook;
    if (setjmp(frCancelJump) == 0) {
        frCancelArmed = true;
        FC_TRY(c) {
            PjWorkspace* w = pjWorkspaceOpen(c, (const char*)o->files->items[0]);
            const char* error = auBegin(c, o, w, prelude, storeRoot, &po);
            if (!error) error = auBefore(w);
            if (error) result = auOutcome(error, NULL).exit;
        } FC_CATCH(c) {
            frFailure(c, 2, c->err.message ? c->err.message : "?");
            result = 2;
        } FC_END_TRY;
        frCancelArmed = false;
    } else { fprintf(stderr, "Build cancelled.\n"); result = 3; }
    frFlushPending();
    fcMonitorStepHook = NULL; fcOnReport = NULL; pjOnWarning = NULL; nbMonitorLine = NULL; pjMonitorOut = NULL;
    pjPublishScriptHook = NULL; pjPublishBuildHook = NULL; pjPublishPlanHook = NULL;
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
    frPlain = NULL;
    au.on = false;
    fcCtxFree(c);
    fcBufFree(&ignored);
    return result;
}
