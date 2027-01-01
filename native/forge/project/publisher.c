/* native/forge/project/publisher.c - `publish`: every project of a solution that has publish settings (or the named one) built and put into its folder with its
 * content and companions, the stamps of what was built (a program whose stamp fits is up to date and not built again), the checks before a folder is
 * emptied, the summary. In a solution the programs share one folder, with the assets of the solution; the projects with the tag `uninstaller` come after the
 * others, those with the tag `installer` last: they pack the folder and lie beside it. The engines `native` and `vm` (a program that carries the VM, build/cvm.c) and the packages of libraries. The key of a stamp hashes
 * forge itself: another forge builds the program again. */

/* what a publish asks; the fields after `rebuild` come from a script (tools/automation.c; NULL, -1: as the project says) */
typedef struct PjPublishOptions {
    const char* toolchain; bool includeDisabled; int quick; bool rebuild;
    const char* target; const char* mode; const char* engine; const char* output; FcList* defines; FcList* folders; int clean; FcList* resources;
} PjPublishOptions;
static PjPublishOptions pjPublishOptionsOf(const char* toolchain, bool includeDisabled, int quick) {
    PjPublishOptions o;
    memset(&o, 0, sizeof o);
    o.toolchain = toolchain; o.includeDisabled = includeDisabled; o.quick = quick; o.clean = -1;
    return o;
}
typedef struct PjPublishResult {
    PjLoaded* project; bool ok, skipped, upToDate; const char* program; const char* engine; const char* mode; const char* targetName;
    FcList* folders; int filesCopied; const char* error; FcList* diagnostics; const char* arch; const char* version;
} PjPublishResult;

static const char* pjPublishSummary;   /* the summary of the last pjPublish */
/* tcTextOf: the overlays of the command line (`--overlay`) put into each plan after it is made (tools/commands.c); NULL: the files */
static void (*pjPublishPlanHook)(FcCtx* c, const void* state, PjPlan* plan);
static const void* pjPublishHookState;
static const char* nsDescribe(FcCtx* c);   /* (project/standard.c: CompileErrors.Describe) */
static void pjLog(const char* line) { if (pjMonitorOut) { fcBufStr(pjMonitorOut, line); fcBufChar(pjMonitorOut, '\n'); } }

/* ---- the stamps: obj/<tag>/<type>/publish.json, obj/package.json of a library ---- */
static const char* pjStampFile(FcCtx* c, const PjLoaded* p, const char* tag, const char* type, const char* mode, int quick) {
    if (!tag) return nbCombine(c, nbCombine(c, p->project->directory, "obj"), "package.json");
    return nbCombine(c, pjObjectFolder(c, p->project->directory, tag, type, mode, quick), "publish.json");
}
/* what the stamp of an output looks at: the program; of a folder (the toolchain `files`) the C of the program in it */
static const char* pjStampedFile(FcCtx* c, const char* output) {
    FcList* files;
    int i;
    if (!nbDirExists(output)) return output;
    files = fcListNew(c);
    pkFilesBelow(c, pjFull(c, output, "."), files);
    for (i = 0; i < files->count; i++) if (streq0(pjFileName((const char*)files->items[i]), "fire_program.c")) return (const char*)files->items[i];
    return output;
}
static void pjHashAdd(FcCtx* c, FcSha256* h, const char* text) {
    FcBuf b = {0};
    uint8_t len[4];
    uint32_t n;
    (void)c;
    if (!text) text = "\xC0\x80";   /* ("\0": one unit 0) */
    fcBufStr(&b, "");
    fcOut8(&b, text);
    n = (uint32_t)b.len;
    len[0] = (uint8_t)n; len[1] = (uint8_t)(n >> 8); len[2] = (uint8_t)(n >> 16); len[3] = (uint8_t)(n >> 24);
    fcShaUpdate(h, len, 4);
    fcShaUpdate(h, (const uint8_t*)b.p, b.len);
    fcBufFree(&b);
}
static void pjHashFile(FcCtx* c, FcSha256* h, const char* path) {
    struct stat st;
    pjHashAdd(c, h, path);
    pjHashAdd(c, h, pjFileTime(path, &st) ? fcFmt(c, "%lld:%lld", (long long)st.st_size, (long long)pjMtimeTicks(&st)) : "missing");
}
/* the files the sources embed (`new Resource("path")`): their build action does not matter - most are `ignore` - and a changed one builds the program again */
typedef struct PjEmbedded { FcCtx* c; FcSha256* h; FcDict* seen; const char* folder; } PjEmbedded;
static const char* pjEmbeddedFile(void* state, const char* written) {
    PjEmbedded* e = (PjEmbedded*)state;
    const char* full = pjFull(e->c, pjReplaceChar(e->c, written, '\\', '/'), e->folder);
    if (fcSetAdd(e->seen, full)) pjHashFile(e->c, e->h, full);
    return written;
}
static void pjHashEmbedded(FcCtx* c, FcSha256* h, const FcList* sources) {
    PjEmbedded e;
    int i, k;
    e.c = c; e.h = h; e.seen = fcDictNew(c, FC_KEY_STR);
    for (i = 0; i < sources->count; i++) {
        const PjSource* s = (const PjSource*)sources->items[i];
        FcList* lines;
        if (!s->text || !strstr(s->text, "Resource")) continue;
        e.folder = fcDirectoryName(c, s->path);
        lines = fgSplit(c, s->text, '\n');
        for (k = 0; k < lines->count; k++) if (strstr((const char*)lines->items[k], "Resource")) pjMapResourcePaths(c, (const char*)lines->items[k], pjEmbeddedFile, &e);
    }
}
static void pjHashProject(FcCtx* c, FcSha256* h, const PjLoaded* p, const FcList* sources) {
    FcList* content = pjBuildContentFiles(c, p);
    FcDict* copies = fcDictNew(c, FC_KEY_STR);
    int i;
    pjHashFile(c, h, p->project->filePath);
    for (i = 0; i < sources->count; i++) {
        const PjSource* s = (const PjSource*)sources->items[i];
        const char* hex = fcSha256OfText(c, s->text);
        char* upper = (char*)fcStr(c, hex);
        char* q;
        for (q = upper; *q; q++) *q = (char)toupper((unsigned char)*q);
        pjHashAdd(c, h, s->path);
        pjHashAdd(c, h, upper);
    }
    for (i = 0; i < p->copyFiles->count; i++) fcSetAdd(copies, ((PjCopyItem*)p->copyFiles->items[i])->source);
    for (i = 0; i < content->count; i++) if (!fcDictHas(copies, content->items[i])) pjHashFile(c, h, (const char*)content->items[i]);
    pjHashEmbedded(c, h, sources);
}
static int pjCmpLibraryImport(const void* a, const void* b) { return strcmp((*(const PjLibrary* const*)a)->importName, (*(const PjLibrary* const*)b)->importName); }
static const char* pjSettingsJson(FcCtx* c, const PjSettings* s);
static const char* pjStampKey(FcCtx* c, const PjPlan* plan, const char* engine, const char* mode, const FgTarget* target, const NbToolchain* toolchain, const char* output, const NbConfig* config, int quick) {
    FcSha256 h;
    FcList* libs;
    int i;
    char self[4096];
#ifdef _WIN32
    if (!fwSelfPath(self, sizeof self)) self[0] = 0;
#else
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    self[n > 0 ? n : 0] = 0;
#endif
    fcShaInit(&h);
    pjHashAdd(c, &h, "fire publish 1");
    pjHashFile(c, &h, self);
    pjHashFile(c, &h, self);
    pjHashAdd(c, &h, engine); pjHashAdd(c, &h, mode); pjHashAdd(c, &h, target ? target->name : NULL); pjHashAdd(c, &h, pjFull(c, output, "."));
    if (toolchain) {
        FcList* args = fcListNew(c);
        pjHashAdd(c, &h, nbKind(toolchain)); pjHashAdd(c, &h, toolchain->compiler); pjHashAdd(c, &h, toolchain->optimization);
        if (toolchain->args) for (i = 0; i < toolchain->args->count; i++) fcListAdd(c, args, toolchain->args->items[i]);
        pjHashAdd(c, &h, fgJoin(c, args, " "));
    }
    if (config) { pjHashAdd(c, &h, config->linkage); if (config->path) pjHashFile(c, &h, config->path); }
    if (quick >= 0) pjHashAdd(c, &h, fcFmt(c, "quick %d", quick));
    pjHashAdd(c, &h, pjSettingsJson(c, plan->settings));
    for (i = 0; i < plan->packages->count; i++) { const PjReference* r = (const PjReference*)plan->packages->items[i]; pjHashAdd(c, &h, fcFmt(c, "%s@%s", r->package, r->version ? r->version : "")); }
    pjHashProject(c, &h, plan->project, plan->sources);
    libs = fcListCopy(c, plan->libraries);
    pjStableSort(libs, pjCmpLibraryImport);
    for (i = 0; i < libs->count; i++) { const PjLibrary* l = (const PjLibrary*)libs->items[i]; pjHashAdd(c, &h, l->importName); pjHashProject(c, &h, l->project, l->sources); }
    return fcShaHex(c, &h);
}
/* JsonSerializer.Serialize(plan.Settings): the default options (names as declared, nulls written, the default encoder) */
static const char* pjSettingsJson(FcCtx* c, const PjSettings* s) {
    FcBuf b = {0};
    int i;
#define PJS(name, v) do { fcBufStr(&b, "\"" name "\":"); if (v) fjEscape(&b, v, false); else fcBufStr(&b, "null"); fcBufChar(&b, ','); } while (0)
#define PJI(name, v) do { fcBufStr(&b, "\"" name "\":"); if ((v) != FC_NULL_INT) fcBufFmt(&b, "%d", v); else fcBufStr(&b, "null"); fcBufChar(&b, ','); } while (0)
#define PJL(name, l) do { fcBufStr(&b, "\"" name "\":"); if (l) { fcBufChar(&b, '['); for (i = 0; i < (l)->count; i++) { if (i) fcBufChar(&b, ','); fjEscape(&b, (const char*)(l)->items[i], false); } fcBufChar(&b, ']'); } else fcBufStr(&b, "null"); fcBufChar(&b, ','); } while (0)
    fcBufStr(&b, "{");
    if (s->arrayWidth) PJI("ArrayWidth", s->arrayWidth);   /* (only where it is set: a project without one keeps its hash) */
    PJS("Subsystem", s->subsystem); PJS("Mode", s->mode); PJI("FloatWidth", s->floatWidth); PJI("IntWidth", s->intWidth); PJS("Name", s->name); PJS("Codename", s->codename);
    PJS("Description", s->description); PJS("Author", s->author); PJS("License", s->license); PJS("Comments", s->comments); PJS("Icon", s->icon); PJS("Version", s->version);
    PJS("FileVersion", s->fileVersion); PJL("Defines", s->defines); PJS("Engine", s->engine); PJS("Target", s->target); PJS("Toolchain", s->toolchain); PJS("Linkage", s->linkage);
    fcBufStr(&b, "\"Stripping\":");
    if (!s->stripping) fcBufStr(&b, "null");
    else if (strlen(s->stripping) == 1 && isdigit((unsigned char)s->stripping[0])) fcBufFmt(&b, "%d", s->stripping[0] - '0');
    else fjEscape(&b, s->stripping, false);
    fcBufChar(&b, ',');
    PJS("Optimize", s->optimize); PJS("Output", s->output); PJS("TypeChecking", s->typeChecking); PJS("GlobalJobs", s->globalJobs); PJS("StackTrace", s->stackTrace); PJS("StackGuard", s->stackGuard); PJS("MemoryReserve", s->memoryReserve); PJL("Arguments", s->arguments); PJS("Port", s->port);
    fcBufStr(&b, "\"Baud\":");
    if (s->baud != FC_NULL_INT) fcBufFmt(&b, "%d", s->baud); else fcBufStr(&b, "null");
    if (s->noWarn) { fcBufChar(&b, ','); PJL("NoWarn", s->noWarn); b.p[--b.len] = 0; }   /* (only where it is set: the stamps of before stay valid) */
    if (s->resources) {   /* (of a build script: the name and the file as it is) */
        struct stat st;
        fcBufStr(&b, ",\"Resources\":{");
        for (i = 0; i + 1 < s->resources->count; i += 2) {
            if (i) fcBufChar(&b, ',');
            fjEscape(&b, (const char*)s->resources->items[i], false);
            fcBufChar(&b, ':');
            fjEscape(&b, pjFileTime((const char*)s->resources->items[i + 1], &st) ? fcFmt(c, "%s:%lld:%lld", (const char*)s->resources->items[i + 1], (long long)st.st_size, (long long)pjMtimeTicks(&st)) : "missing", false);
        }
        fcBufChar(&b, '}');
    }
    fcBufStr(&b, "}");
#undef PJS
#undef PJI
#undef PJL
    return fcBufDone(c, &b);
}
static bool pjIsUpToDate(FcCtx* c, const char* path, const char* key, const char* output) {
    const char* text;
    FjError error;
    FjValue* v;
    FjValue* x;
    struct stat st;
    if (!key || !nbFileExists(path) || !(text = pjReadAllText(c, path))) return false;
    if (!(v = fjParse(c, text, &error, NULL)) || v->kind != FJK_OBJECT) return false;
    if (!(x = fjProp(v, "Key")) || x->kind != FJK_STRING || !streq0(x->text, key)) return false;
    if (!(x = fjProp(v, "Output")) || x->kind != FJK_STRING || !streq0(x->text, pjFull(c, output, "."))) return false;
    if (!pjFileTime(pjStampedFile(c, output), &st)) return false;
    if (!(x = fjProp(v, "Length")) || x->kind != FJK_NUMBER || atoll(x->text) != (long long)st.st_size) return false;
    if (!(x = fjProp(v, "Time")) || x->kind != FJK_STRING || !streq0(x->text, fcFmt(c, "%lld", (long long)pjMtimeTicks(&st)))) return false;
    return true;
}
static void pjWriteStamp(FcCtx* c, const char* path, const char* key, const char* output) {
    struct stat st;
    bool exists = pjFileTime(pjStampedFile(c, output), &st);
    FcBuf b = {0};
    if (!key) return;
    nbMkdirs(c, fcDirectoryName(c, path));
    fcBufStr(&b, "{\"Key\":");
    fjEscape(&b, key, false);
    fcBufStr(&b, ",\"Output\":");
    fjEscape(&b, pjFull(c, output, "."), false);
    fcBufFmt(&b, ",\"Length\":%lld,\"Time\":\"%lld\"}", exists ? (long long)st.st_size : 0LL, exists ? (long long)pjMtimeTicks(&st) : 0LL);
    nbWriteText(c, path, fcBufDone(c, &b));
}

/* Companions: the program and the files of the same name with another extension (not the statistics, not .tmp/.stub), with linkage shared the libraries */
static FcList* pjCompanions(FcCtx* c, const char* program, const char* linkage) {
    FcList* files = fcListNew(c);
    const char* full = pjFull(c, program, ".");
    const char* folder = fcDirectoryName(c, full);
    const char* stem = pjStem(c, full);
    const char* name = pjFileName(full);
    bool shared = linkage && pjIEq(linkage, "shared");
    FcList* names = fcListNew(c);
    int i;
    fcListAdd(c, files, (void*)full);
    pjEnumerate(c, folder, names, NULL);
    for (i = 0; i < names->count; i++) {
        const char* n = (const char*)names->items[i];
        const char* ext = pjExtension(c, n);
        const char* lowerExt = pjLower(c, ext);
        bool sameName, library;
        if (streq0(n, name)) continue;
        if (fcEndsWith(pjLower(c, n), ".tmp") || fcEndsWith(pjLower(c, n), ".stub") || strstr(pjLower(c, n), ".stats.")) continue;
        sameName = streq0(pjStem(c, n), stem) && *ext;
        library = shared && (streq0(lowerExt, ".so") || streq0(lowerExt, ".dll") || streq0(lowerExt, ".dylib"));
        if (sameName || library) fcListAdd(c, files, (void*)nbCombine(c, folder, n));
    }
    return files;
}
/* CleanProblem: why a folder must not be emptied (NULL: it may) */
static bool pjInsideOrSame(FcCtx* c, const char* dir, const char* full) {
    const char* d;
    if (!dir) return false;
    d = pjTrimEndSep(c, pjFull(c, dir, "."));
    return streq0(d, full) || fcStartsWith(d, fcFmt(c, "%s/", full));
}
static bool pjFindBelow(FcCtx* c, const char* dir, bool (*match)(FcCtx* c, const char* name, bool isDir), const char** found, const char* root) {
    FcList* files = fcListNew(c);
    FcList* folders = fcListNew(c);
    int i;
    pjEnumerate(c, dir, files, folders);
    for (i = 0; i < folders->count; i++) if (match(c, (const char*)folders->items[i], true)) { *found = pjRelative(c, root, nbCombine(c, dir, (const char*)folders->items[i])); return true; }
    for (i = 0; i < files->count; i++) if (match(c, (const char*)files->items[i], false)) { *found = pjRelative(c, root, nbCombine(c, dir, (const char*)files->items[i])); return true; }
    for (i = 0; i < folders->count; i++) {
        const char* sub = nbCombine(c, dir, (const char*)folders->items[i]);
        struct stat st;
        if (lstat(sub, &st) == 0 && S_ISLNK(st.st_mode)) continue;
        if (pjFindBelow(c, sub, match, found, root)) return true;
    }
    return false;
}
static bool pjIsGit(FcCtx* c, const char* name, bool isDir) { (void)c; (void)isDir; return pjIEq(name, ".git"); }
static bool pjIsProjFile(FcCtx* c, const char* name, bool isDir) { return !isDir && pjIEq(pjExtension(c, name), ".fireproj"); }
static bool pjIsSlnFile(FcCtx* c, const char* name, bool isDir) { return !isDir && pjIEq(pjExtension(c, name), ".firesln"); }
static const char* pjCleanProblem(FcCtx* c, PjWorkspace* w, const char* folder) {
    const char* full = pjTrimEndSep(c, pjFull(c, folder, "."));
    const char* home = getenv("HOME");
    const char* found;
    int i;
    if (!*full || fcIsRootDir(full)) return "it is the root of a drive";
    if (home && *home && streq0(pjTrimEndSep(c, home), full)) return "it is the home folder";
    if (w->solution && pjInsideOrSame(c, w->solution->directory, full)) return "the solution is in it";
    for (i = 0; i < w->all->count; i++) { PjLoaded* p = (PjLoaded*)w->all->items[i]; if (pjInsideOrSame(c, p->project->directory, full)) return fcFmt(c, "the project %s is in it", p->project->name); }
    if (!nbDirExists(full)) return NULL;
    if (pjFindBelow(c, full, pjIsGit, &found, full)) return "it holds a git repository";
    if (pjFindBelow(c, full, pjIsProjFile, &found, full)) return fcFmt(c, "it holds the project file %s", found);
    if (pjFindBelow(c, full, pjIsSlnFile, &found, full)) return fcFmt(c, "it holds the solution file %s", found);
    return NULL;
}
static int pjEmptyFolder(FcCtx* c, const char* folder) {
    FcList* files = fcListNew(c);
    FcList* folders = fcListNew(c);
    int i, n = 0;
    pjEnumerate(c, folder, files, folders);
    for (i = 0; i < folders->count; i++) {
        const char* sub = nbCombine(c, folder, (const char*)folders->items[i]);
        struct stat st;
        if (lstat(sub, &st) == 0 && S_ISLNK(st.st_mode)) { if (unlink(sub) == 0) n++; }
        else { nbDeleteTree(c, sub); if (!nbDirExists(sub)) n++; }
    }
    for (i = 0; i < files->count; i++) if (unlink(nbCombine(c, folder, (const char*)files->items[i])) == 0) n++;
    return n;
}

static PjPublishResult* pjPublishFail(FcCtx* c, PjLoaded* project, const char* error, FcList* diagnostics, const char* engine, const char* mode) {
    PjPublishResult* r = (PjPublishResult*)fcAlloc(c, sizeof *r);
    pjLog(fcFmt(c, "%s: error: %s", project->project->name, pjTrimEndWs(c, error)));
    r->project = project; r->error = error; r->diagnostics = diagnostics ? diagnostics : fcListNew(c); r->engine = engine; r->mode = mode; r->folders = fcListNew(c);
    return r;
}
static const char* pjDateNow(FcCtx* c) {
    time_t t = time(NULL);
    struct tm tmv;
    char b[32];
    localtime_r(&t, &tmv);
    strftime(b, sizeof b, "%Y-%m-%d %H:%M", &tmv);
    return fcStr(c, b);
}
/* one `publish`: its projects, the files it put into the folders (full path -> PjPublished), these folders, and of them those the programs of the solution share */
typedef struct PjPublished { const PjLoaded* project; const char* source; } PjPublished;
typedef struct PjPublishRun { FcList* projects; FcDict* files; FcList* folders; FcList* shared; } PjPublishRun;
static bool pjSameContent(const char* a, const char* b) {
    size_t na = 0, nb = 0;
    uint8_t* x = fbReadFile(a, &na);
    uint8_t* y = fbReadFile(b, &nb);
    bool same = x && y && na == nb && memcmp(x, y, na) == 0;
    free(x); free(y);
    return same;
}
static bool pjOwnTargets(const PjProject* p) { return p->publish && p->publish->targets && p->publish->targets->count > 0; }
/* the name of the installer of a solution: <solution>[-<version>]-<tag>-setup, with the version of the solution, else that of the installer */
static const char* pjInstallerName(FcCtx* c, const PjSolution* s, const PjSettings* settings, const char* tag) {
    const char* version = s->settings && !pjIsWhite(s->settings->version) ? s->settings->version : settings->version;
    return pjReplaceChar(c, fcFmt(c, "%s%s%s-%s-setup", s->name, pjIsWhite(version) ? "" : "-", pjIsWhite(version) ? "" : version, tag), '/', '_');
}
/* a project of the solution that publishes into the folder of `project` (the default one of its kind) and is not part of this run (NULL: none) */
static const PjLoaded* pjPublishMissing(const PjWorkspace* w, const PjPublishRun* run, const PjLoaded* project) {
    int i;
    for (i = 0; w->solution && i < w->members->count; i++) {
        const PjLoaded* p = (const PjLoaded*)w->members->items[i];
        if (!pjPublishes(p->project) || pjOwnTargets(p->project) || p->project->type != project->project->type || pjPublishRank(p->project) == 2) continue;
        if (!pjInList(run->projects, p)) return p;
    }
    return NULL;
}
/* what the build of a publish made (or, `dry`, would make): the program and what it was built for */
typedef struct PjPublishBuild {
    PjPlan* plan; const char* engine; const char* mode; const char* tag; const char* output; bool upToDate; FcList* diagnostics;
    NbConfig* config; const FgTarget* target; const NbToolchain* toolchain;
} PjPublishBuild;
/* the build of a publish (NULL: good). `dry`: nothing is built, `out` says what would be, where and for what */
static PjPublishResult* pjPublishBuild(FcCtx* c, PjOut* po, PjWorkspace* w, PjLoaded* project, const PjPublishOptions* options, const char* prelude, const char* storeRoot, bool dry, PjPublishBuild* out) {
    PjPlan* volatile plan = NULL;
    const char* volatile planError = NULL;
    const char* volatile engine;
    const char* modeName;
    const char* targetName;
    const char* volatile toolchainName;
    int mode;
    const char* volatile tag = NULL;     /* (projectmodel.c, "the folders of a build"; NULL: a package) */
    const char* volatile stamp = NULL;
    const char* volatile output = NULL;
    volatile bool upToDate = false;
    const char* volatile key = NULL;
    const char* volatile bumped = NULL;   /* versionAutoIncrement: the new version (written back once the build succeeded) */
    const NbToolchain* volatile keyToolchain = NULL;   /* (what the key of the stamp was made of: made again after the version is written) */
    volatile int keyQuick = -1;
    const NbToolchain* volatile publishToolchain = NULL;
    NbConfig* volatile config = NULL;
    const FgTarget* volatile target = NULL;
    FcList* diagnostics = fcListNew(c);
    PjPublishResult* volatile failed = NULL;
    int i;
    FC_TRY(c) {
        plan = pjPlanCreate(w, project, false);
        if (pjPublishPlanHook) pjPublishPlanHook(c, pjPublishHookState, plan);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
        planError = c->err.message;
    } FC_END_TRY;
    if (planError) return pjPublishFail(c, project, planError, NULL, "", "");
    if (plan->errors->count > 0) return pjPublishFail(c, project, fgJoin(c, plan->errors, "\n"), NULL, "", "");
    if (pjMonitorOut && !dry) pjFileNotes(c, plan, pjMonitorOut);
    if (options->defines && options->defines->count > 0) {
        PjSettings* s = (PjSettings*)fcAlloc(c, sizeof *s);
        *s = *plan->settings;
        s->defines = s->defines ? fcListCopy(c, s->defines) : fcListNew(c);
        for (i = 0; i < options->defines->count; i++) fcListAdd(c, s->defines, options->defines->items[i]);
        plan->settings = s;
    }
    if (options->resources) {
        PjSettings* s = (PjSettings*)fcAlloc(c, sizeof *s);
        *s = *plan->settings;
        s->resources = options->resources;
        plan->settings = s;
    }
    if (options->output) {
        PjSettings* s = (PjSettings*)fcAlloc(c, sizeof *s);
        *s = *plan->settings;
        s->output = options->output;
        plan->settings = s;
    }
    /* Choices */
    engine = options->engine ? options->engine : project->project->publish && project->project->publish->engine ? project->project->publish->engine : plan->settings->engine ? plan->settings->engine : "native";
    modeName = options->mode ? options->mode : project->project->publish && project->project->publish->mode ? project->project->publish->mode : "release";
    targetName = options->target ? options->target : project->project->publish && project->project->publish->target ? project->project->publish->target : plan->settings->target;
    toolchainName = project->project->publish && project->project->publish->toolchain ? project->project->publish->toolchain : plan->settings->toolchain;
    mode = pjIEq(modeName, "debug") ? 0 : pjIEq(modeName, "release") ? 1 : pjIEq(modeName, "performance") ? 2 : -1;
    if (mode < 0) return pjPublishFail(c, project, fcFmt(c, "'%s' is no mode (debug, release, performance).", modeName), NULL, "", "");
    FC_TRY(c) {
        if (project->project->type == PJ_LIBRARY) {
            engine = "package";
            output = pjPackagePathFor(c, plan, NULL);
            key = dry ? NULL : pjStampKey(c, plan, "package", modeName, NULL, NULL, output, NULL, -1);
            upToDate = dry ? true : !options->rebuild && pjIsUpToDate(c, stamp = pjStampFile(c, project, NULL, NULL, NULL, -1), key, output);
            if (!upToDate) {
                bumped = pjAutoVersion(c, plan);
                pjLog(fcFmt(c, "%s: packing the library (a library is published as its package)", project->project->name));
                output = pjPackLibrary(c, po, plan, NULL, prelude, storeRoot, true);
            }
        } else if (streq0(engine, "native")) {
            NbToolchain* toolchain;
            bool files;
            NbBuild b;
            NbResult res;
            FcCtx step;
            volatile bool broken = false;
            config = nbConfigFindFor(c, project->project->filePath);
            if (plan->settings->linkage) config->linkage = plan->settings->linkage;
            if (!config->splitGiven) config->split = FG_SPLIT_OFF;
            config->quick = options->quick;
            target = nbResolveTarget(c, config, targetName);
            toolchain = nbResolveToolchain(c, config, target, options->toolchain ? options->toolchain : toolchainName, NB_PURPOSE_PUBLISH);
            publishToolchain = toolchain;
            files = streq0(nbKind(toolchain), "files");
            tag = pjBuildTag(c, modeName, target, toolchain);
            output = plan->settings->output && !files ? plan->settings->output
                : files ? pjOutputFolder(c, project->project->directory, tag)
                : pjProgramPath(c, project->project->directory, project->project->name, tag, target->programExtension);
            stamp = pjStampFile(c, project, tag, NULL, modeName, options->quick);
            key = dry ? NULL : pjStampKey(c, plan, engine, modeName, target, toolchain, output, config, options->quick);
            upToDate = dry ? true : !options->rebuild && pjIsUpToDate(c, stamp, key, output);
            if (!upToDate) {
                bumped = pjAutoVersion(c, plan);
                keyToolchain = toolchain; keyQuick = options->quick;
                pjLog(fcFmt(c, "%s: building natively for %s (%s, %s%s)", project->project->name, target->name, modeName, nbKind(toolchain),
                    options->quick >= 0 ? fcFmt(c, ", %s", nbQuickLabel(c, options->quick, nbKind(toolchain))) : ""));
                nbMkdirs(c, files ? pjFull(c, output, ".") : fcDirectoryName(c, pjFull(c, output, ".")));
                pjApplyBuildSettings(c, config, plan);
                memset(&b, 0, sizeof b);
                b.prelude = prelude; b.storeRoot = storeRoot; b.mode = mode;
                b.link = pjNbLink;
                b.overlay = pjNbOverlay;
                b.project = plan;
                if (!files) pjBuildFolders(c, &b, plan, tag, modeName, options->quick);
                pjStepInit(&step);
                nbMonitorLine = pjMonitorLine;
                FC_TRY(&step) {
                    res = nbBuild(&step, &b, config, target, toolchain, output);
                } FC_CATCH(&step) {
                    FcList* errs;
                    if (!pjIsCompileErrorKind(step.err.kind) && step.err.kind != FC_ERR_NATIVE) { nbMonitorLine = NULL; c->err = step.err; fcRethrow(c); }
                    errs = fcDiagnosticsOf(&step, &step.err, NULL);
                    for (i = 0; i < errs->count; i++) fcListAdd(c, diagnostics, errs->items[i]);
                    broken = true;
                    res.ok = false;
                    res.log = step.err.kind == FC_ERR_NATIVE ? fcFmt(c, "Not supported by the native backend yet: %s", step.err.message) : "";
                    if (step.err.kind != FC_ERR_NATIVE) res.log = fcStr(c, nsDescribe(&step));   /* (BuildSafe: CompileErrors.Describe) */
                    res.error = NULL;
                } FC_END_TRY;
                nbMonitorLine = NULL;
                (void)broken;
                for (i = 0; i < step.diags->count; i++) fcListAdd(c, diagnostics, step.diags->items[i]);
                if (!res.ok) {
                    FcList* lines = fgSplit(c, pjTrimEndWs(c, fgReplace(c, res.log ? res.log : "", "\r\n", "\n")), '\n');
                    const char* first = NULL;
                    int from = nbVerbose() && lines->count > 30 ? lines->count - 30 : 0;   /* (the short log has only the errors) */
                    if (res.error) {
                        FcDiagnostic* d = (FcDiagnostic*)fcAlloc(c, sizeof *d);
                        d->line = 0; d->message = res.error; d->severity = FC_SEV_ERROR; d->code = strstr(res.error, "was not found") ? "E7003" : "E7002";
                        fcListInsert(c, diagnostics, 0, d);
                    }
                    for (i = from; i < lines->count; i++) pjLog((const char*)lines->items[i]);
                    for (i = 0; i < diagnostics->count && !first; i++) if (((FcDiagnostic*)diagnostics->items[i])->severity == FC_SEV_ERROR) first = ((FcDiagnostic*)diagnostics->items[i])->message;
                    failed = pjPublishFail(c, project, first ? first : "the native build failed (see the build log)", diagnostics, engine, modeName);
                } else output = res.output;
            }
        } else if (streq0(engine, "vm")) {
            /* a program that carries the VM in C (build/cvm.c) */
            tag = pjBuildTag(c, modeName, NULL, NULL);
            output = plan->settings->output ? plan->settings->output : pjProgramPath(c, project->project->directory, project->project->name, tag, NV_EXTENSION);
            stamp = pjStampFile(c, project, tag, "vm", modeName, -1);
            key = dry ? NULL : pjStampKey(c, plan, engine, modeName, NULL, NULL, output, NULL, -1);
            upToDate = dry ? true : !options->rebuild && pjIsUpToDate(c, stamp, key, output);
            if (!upToDate) {
                FcCtx step;
                PjLinkIn in;
                const char* volatile vmError = NULL;
                volatile bool broken = false;
                bumped = pjAutoVersion(c, plan);
                nvStoreRoot = storeRoot;
                pjLog(fcFmt(c, "%s: building a program with the virtual machine (%s)", project->project->name, modeName));
                nbMkdirs(c, fcDirectoryName(c, pjFull(c, output, ".")));
                memset(&in, 0, sizeof in);
                in.plan = plan; in.prelude = prelude; in.storeRoot = storeRoot; in.modeOverride = mode;
                pjStepInit(&step);
                FC_TRY(&step) {
                    FcStore* store = NULL;
                    FcNatives* registry = NULL;
                    FcLinked* linked;
                    FcList* libraries;
                    const char* error = NULL;
                    in.storeOut = &store;
                    linked = pjLink(&step, &in, &registry);
                    libraries = nvEnsureLibraries(&step, linked, store, registry, NULL);
                    {
                        FcBuf log = {0};
                        int k;
                        FcList* lines;
                        fcBufStr(&log, "");
                        if (!nvPack(&step, linked, libraries, output, &log, &error)) vmError = fcStr(c, error);
                        lines = fgSplit(c, fcStr(c, log.p), '\n');
                        for (k = 0; k < lines->count; k++) if (*(const char*)lines->items[k]) pjLog(fcFmt(c, "%s: %s", project->project->name, (const char*)lines->items[k]));
                        fcBufFree(&log);
                    }
                } FC_CATCH(&step) {
                    FcList* errs;
                    if (step.err.kind == FC_ERR_PACKAGE) vmError = fcStr(c, step.err.message);
                    else if (!pjIsCompileErrorKind(step.err.kind)) { c->err = step.err; fcRethrow(c); }
                    else {
                        errs = fcDiagnosticsOf(&step, &step.err, NULL);
                        for (i = 0; i < errs->count; i++) fcListAdd(c, diagnostics, errs->items[i]);
                        broken = true;
                    }
                } FC_END_TRY;
                for (i = 0; i < step.diags->count; i++) fcListAdd(c, diagnostics, step.diags->items[i]);
                if (broken) {
                    const char* first = NULL;
                    for (i = 0; i < diagnostics->count && !first; i++) if (((FcDiagnostic*)diagnostics->items[i])->severity == FC_SEV_ERROR) first = ((FcDiagnostic*)diagnostics->items[i])->message;
                    failed = pjPublishFail(c, project, first ? first : "it does not compile", diagnostics, engine, modeName);
                } else if (vmError) failed = pjPublishFail(c, project, vmError, NULL, engine, modeName);
            }
        } else failed = pjPublishFail(c, project, fcFmt(c, "'%s' is no engine (vm, native).", engine), NULL, "", "");
    } FC_CATCH(c) {
        if (c->err.kind == FC_ERR_INTERNAL && c->err.message && fcStartsWith(c->err.message, "native-config: ")) failed = pjPublishFail(c, project, c->err.message + 15, NULL, engine, modeName);
        else if (c->err.kind == FC_ERR_PROJECT || c->err.kind == FC_ERR_PACKAGE) failed = pjPublishFail(c, project, c->err.message, NULL, engine, modeName);
        else if (pjIsCompileErrorKind(c->err.kind)) failed = pjPublishFail(c, project, c->err.message, fcDiagnosticsOf(c, &c->err, NULL), engine, modeName);
        else fcRethrow(c);
    } FC_END_TRY;
    if (failed) return failed;
    out->plan = plan; out->engine = engine; out->mode = modeName; out->tag = tag; out->output = output; out->upToDate = upToDate; out->diagnostics = diagnostics;
    out->config = config; out->target = target; out->toolchain = publishToolchain;
    if (dry) return NULL;
    if (upToDate) pjLog(fcFmt(c, "%s: %s is up to date (not built again)", project->project->name, pjRelative(c, project->project->directory, pjFull(c, output, "."))));
    else {
        if (bumped) {
            if (pjWriteProjectVersion(c, project->project->filePath, bumped)) {
                pjLog(fcFmt(c, "%s: version %s (versionAutoIncrement, written into %s)", project->project->name, bumped, nbFileName(project->project->filePath)));
                /* (the key of the stamp holds the settings and the project file: made again of both as they are now - the next publish without a change is
                 * up to date and takes no number) */
                key = dry ? NULL : pjStampKey(c, plan, project->project->type == PJ_LIBRARY ? "package" : engine, modeName, target, keyToolchain, output, config, keyQuick);
            } else pjLog(fcFmt(c, "%s: warning: the version %s could not be written into %s", project->project->name, bumped, project->project->filePath));
        }
        pjWriteStamp(c, stamp, key, output);
        pjLog(fcFmt(c, "%s: built %s", project->project->name, output));
    }
    return NULL;
}
/* the name of its folder in pub/ */
static const char* pjPublishTag(FcCtx* c, const PjPublishBuild* b) { return pjBuildTag(c, NULL, b->target, b->toolchain); }
/* what goes into the target folders (PjCopyItem*, each with its kind): the program and the files beside it, the libraries, the assets (they lie beside the program too).
 * An installer is one file (or a folder: `into` gets its name) under the name of the solution. */
static FcList* pjPublishItems(FcCtx* c, PjWorkspace* w, PjLoaded* project, const PjPublishBuild* b, bool installer, const char** into) {
    const char* output = b->output;
    bool isFolder = nbDirExists(output);
    FcList* contentItems = project->project->type == PJ_LIBRARY ? fcListNew(c) : pjContentItemsOf(c, b->plan);
    PjCopyResult copiedNext = pjContentCopyTo(c, contentItems, isFolder ? output : fcDirectoryName(c, pjFull(c, output, ".")));
    FcDict* items = fcDictNew(c, FC_KEY_STR);
    FcList* itemList = fcListNew(c);
    int i;
    if (into) *into = NULL;
    for (i = 0; i < copiedNext.problems->count; i++) pjLog(fcFmt(c, "%s: warning: %s", project->project->name, (const char*)copiedNext.problems->items[i]));
    if (isFolder) {
        FcList* files = fcListNew(c);
        pkFilesBelow(c, pjFull(c, output, "."), files);
        for (i = 0; i < files->count; i++) {
            PjCopyItem* item = (PjCopyItem*)fcAlloc(c, sizeof *item);
            item->source = (const char*)files->items[i];
            item->relativePath = pjRelative(c, pjFull(c, output, "."), item->source);
            item->kind = PJ_COPY_PROGRAM;
            fcDictPut(items, item->relativePath, item);
        }
    } else {
        FcList* companions = pjCompanions(c, output, b->config ? b->config->linkage : NULL);
        for (i = 0; i < companions->count; i++) {
            PjCopyItem* item = (PjCopyItem*)fcAlloc(c, sizeof *item);
            const char* ext;
            item->source = (const char*)companions->items[i];
            item->relativePath = pjFileName(item->source);
            ext = pjLower(c, pjExtension(c, item->source));
            item->kind = i == 0 ? PJ_COPY_PROGRAM : streq0(ext, ".so") || streq0(ext, ".dll") || streq0(ext, ".dylib") ? PJ_COPY_LIBRARY
                : streq0(ext, ".desktop") || streq0(ext, ".png") ? PJ_COPY_DESKTOP : PJ_COPY_PROGRAM;
            fcDictPut(items, item->relativePath, item);
        }
    }
    for (i = 0; i < contentItems->count; i++) fcDictPut(items, ((PjCopyItem*)contentItems->items[i])->relativePath, contentItems->items[i]);
    FC_DICT_EACH(items, e) fcListAdd(c, itemList, e->value);
    if (installer) {
        const char* name = pjInstallerName(c, w->solution, b->plan->settings, pjPublishTag(c, b));
        if (isFolder) { if (into) *into = name; }
        else {
            /* (one file for whoever gets it: what else the program needs has to be in it) */
            PjCopyItem* item = (PjCopyItem*)fcAlloc(c, sizeof *item);
            FcList* left = fcListNew(c);
            for (i = 0; i < itemList->count; i++) {
                const char* rel = ((PjCopyItem*)itemList->items[i])->relativePath;
                if (!streq0(rel, pjFileName(output)) && (strchr(rel, '/') || !pjIEq(pjStem(c, rel), pjStem(c, pjFileName(output))))) fcListAdd(c, left, (void*)rel);
            }
            if (left->count > 0) pjLog(fcFmt(c, "%s: warning: an installer is one file, %s %s not published with it (embed them with 'new Resource', link statically, or give publish.targets).", project->project->name,
                fgJoin(c, left, ", "), left->count == 1 ? "is" : "are"));
            item->source = pjFull(c, output, ".");
            item->relativePath = fcFmt(c, "%s%s", name, b->target ? b->target->programExtension : NV_EXTENSION);
            item->kind = PJ_COPY_PROGRAM;
            itemList = fcListNew(c);
            fcListAdd(c, itemList, item);
        }
    }
    return itemList;
}
/* the program of an installer lies beside the shared folder, under the name of the solution */
static bool pjIsInstallerOf(const PjWorkspace* w, const PjLoaded* project) { return w->solution && pjPublishRank(project->project) == 2 && !pjOwnTargets(project->project); }
/* the folders a project publishes into (of a script: those it asked for) */
static FcList* pjPublishFoldersOf(FcCtx* c, PjWorkspace* w, PjLoaded* project, const PjPublishOptions* options, const PjPublishBuild* b, const char* into) {
    FcList* folders = options->folders && options->folders->count > 0 ? fcListCopy(c, options->folders)
        : pjPublishTargetFolders(c, project, w->solution ? w->solution->directory : NULL, pjPublishTag(c, b));
    if (into) folders->items[0] = (void*)nbCombine(c, (const char*)folders->items[0], into);
    return folders;
}
/* two different files of one name cannot both be in a folder of a publish: what is wrong (NULL: good, the files are noted) */
static const char* pjPublishConflict(FcCtx* c, PjPublishRun* run, const PjLoaded* project, const FcList* items, const char* folder) {
    int k;
    for (k = 0; k < items->count; k++) {
        const PjCopyItem* item = (const PjCopyItem*)items->items[k];
        const char* place = nbCombine(c, folder, item->relativePath);
        const PjPublished* other = (const PjPublished*)fcDictGet(run->files, place);
        PjPublished* own;
        if (other && other->project != project && !streq0(other->source, item->source) && !pjSameContent(other->source, item->source))
            return fcFmt(c, "%s: %s already publishes another file of this name there (publish.targets of the project file names a folder of its own).", place, other->project->project->name);
        own = (PjPublished*)fcAlloc(c, sizeof *own);
        own->project = project; own->source = item->source;
        fcDictPut(run->files, place, own);
    }
    return NULL;
}
/* `publish.clean`: the folder is emptied, where that is allowed */
static void pjPublishClean(FcCtx* c, PjWorkspace* w, const PjPublishRun* run, const PjLoaded* project, const char* folder, bool installer, bool given /* the options name the folder: nobody else publishes to it */) {
    const char* refused = pjCleanProblem(c, w, folder);
    const PjLoaded* missing = NULL;
    /* (a folder of several projects: once in a publish, and only when all of them are published - it would take away the others' files) */
    if (!installer && !given && !pjOwnTargets(project->project)) missing = pjPublishMissing(w, run, project);
    if (fcListHasStr(run->folders, folder)) { }
    else if (missing) pjLog(fcFmt(c, "%s: %s is not emptied: %s publishes to it too and is not published now", project->project->name, folder, missing->project->name));
    else if (refused) pjLog(fcFmt(c, "%s: %s is not emptied: %s", project->project->name, folder, refused));
    else if (nbDirExists(folder)) { int removed = pjEmptyFolder(c, folder); pjLog(fcFmt(c, "%s: emptied %s (%d entr%s)", project->project->name, folder, removed, removed == 1 ? "y" : "ies")); }
}
static void pjPublishMark(FcCtx* c, const PjLoaded* project, const char* folder, const char* quickNote) {
    nbWriteText(c, nbCombine(c, folder, PJ_PUBLISH_MARKER), fcFmt(c, "Published by fire: %s (%s). The files here are copies; Publish overwrites them.%s\n", project->project->name, pjDateNow(c), quickNote));
}
/* the scripts of the projects (tools/automation.c; NULL: none runs): the publish of one that has a script for it, else its build - by its build script. `handled`: it was done there. */
static PjPublishResult* (*pjPublishScriptHook)(FcCtx* c, PjWorkspace* w, PjPublishRun* run, PjLoaded* project, const PjPublishOptions* options, bool* handled);
static PjPublishResult* (*pjPublishBuildHook)(FcCtx* c, PjWorkspace* w, PjPublishRun* run, PjLoaded* project, const PjPublishOptions* options, PjPublishBuild* out, bool* handled);
static PjPublishResult* pjPublishOne(FcCtx* c, PjOut* po, PjWorkspace* w, PjPublishRun* run, PjLoaded* project, const PjPublishOptions* options, const char* prelude, const char* storeRoot) {
    PjPublishBuild b;
    PjPublishResult* r;
    FcList* itemList;
    FcList* folders;
    FcList* problems = fcListNew(c);
    const char* into = NULL;
    const char* conflict;
    bool installer = pjIsInstallerOf(w, project), isFolder, handled = false, clean;
    int copied = 0, i;
    if (pjPublishScriptHook) { r = pjPublishScriptHook(c, w, run, project, options, &handled); if (handled) return r; }
    memset(&b, 0, sizeof b);
    r = pjPublishBuildHook ? pjPublishBuildHook(c, w, run, project, options, &b, &handled) : NULL;
    if (!handled) r = pjPublishBuild(c, po, w, project, options, prelude, storeRoot, false, &b);
    if (r) return r;
    isFolder = nbDirExists(b.output);
    itemList = pjPublishItems(c, w, project, &b, installer, &into);
    folders = pjPublishFoldersOf(c, w, project, options, &b, into);
    clean = options->clean >= 0 ? options->clean == 1 : project->project->publish && project->project->publish->clean == 1;
    if (!installer && w->solution && project->project->type == PJ_EXE && !pjOwnTargets(project->project) && !(options->folders && options->folders->count > 0))
        for (i = 0; i < folders->count; i++) if (!fcListHasStr(run->shared, (const char*)folders->items[i])) fcListAdd(c, run->shared, folders->items[i]);
    /* (projects of a solution share pub/<tag>/: two different files of one name cannot both be there) */
    for (i = 0; i < folders->count; i++)
        if ((conflict = pjPublishConflict(c, run, project, itemList, (const char*)folders->items[i])) != NULL) return pjPublishFail(c, project, conflict, b.diagnostics, b.engine, b.mode);
    for (i = 0; i < folders->count; i++) {
        const char* folder = (const char*)folders->items[i];
        PjCopyResult cr;
        int k;
        if (clean && !(installer && !isFolder)) pjPublishClean(c, w, run, project, folder, installer, options->folders && options->folders->count > 0);
        if (!nbMkdirs(c, folder) && !nbDirExists(folder)) { fcListAdd(c, problems, (void*)fcFmt(c, "%s: Could not create the folder.", folder)); continue; }
        if (!fcListHasStr(run->folders, folder)) fcListAdd(c, run->folders, (void*)folder);
        cr = pjContentCopyTo(c, itemList, folder);
        if (!installer || isFolder) pjPublishMark(c, project, folder, options->quick >= 0 && streq0(b.engine, "native") ? fcFmt(c, " %s: a quick build for tests, not a release.", nbQuickLabel(c, options->quick, NULL)) : "");
        copied += cr.copied->count;
        for (k = 0; k < cr.problems->count; k++) fcListAdd(c, problems, (void*)fcFmt(c, "%s: %s", folder, (const char*)cr.problems->items[k]));
        pjLog(fcFmt(c, "%s: %s: %d file%s copied%s", project->project->name, folder, cr.copied->count, cr.copied->count == 1 ? "" : "s", cr.upToDate > 0 ? fcFmt(c, ", %d up to date", cr.upToDate) : ""));
    }
    if (problems->count > 0) return pjPublishFail(c, project, fgJoin(c, problems, "\n"), b.diagnostics, b.engine, b.mode);
    r = (PjPublishResult*)fcAlloc(c, sizeof *r);
    r->project = project; r->ok = true; r->upToDate = b.upToDate; r->program = b.output; r->engine = b.engine; r->mode = b.mode;
    r->targetName = b.target ? b.target->name : streq0(b.engine, "vm") ? "vm" : NULL;
    r->folders = folders; r->filesCopied = copied; r->diagnostics = b.diagnostics; r->arch = pjPublishTag(c, &b); r->version = b.plan->settings->version;
    return r;
}
/* the assets of the solution into the folders its programs share (NULL: good, else what is wrong) */
static const char* pjPublishSolutionAssets(FcCtx* c, PjWorkspace* w, PjPublishRun* run) {
    const char* name = w->solution->name;
    FcList* problems = fcListNew(c);
    FcList* assets = pjSolutionAssets(w, problems);
    int i, k;
    for (i = 0; i < run->shared->count && problems->count == 0; i++) {
        const char* folder = (const char*)run->shared->items[i];
        PjCopyResult cr;
        for (k = 0; k < assets->count; k++) {
            const PjCopyItem* item = (const PjCopyItem*)assets->items[k];
            const char* place = nbCombine(c, folder, item->relativePath);
            const PjPublished* other = (const PjPublished*)fcDictGet(run->files, place);
            if (other && !pjSameContent(other->source, item->source))
                fcListAdd(c, problems, (void*)fcFmt(c, "%s: %s already publishes another file of this name there", place, other->project->project->name));
        }
        if (problems->count > 0 || assets->count == 0) break;
        cr = pjContentCopyTo(c, assets, folder);
        for (k = 0; k < cr.problems->count; k++) fcListAdd(c, problems, (void*)fcFmt(c, "%s: %s", folder, (const char*)cr.problems->items[k]));
        pjLog(fcFmt(c, "%s: %s: %d asset%s of the solution copied%s", name, folder, cr.copied->count, cr.copied->count == 1 ? "" : "s", cr.upToDate > 0 ? fcFmt(c, ", %d up to date", cr.upToDate) : ""));
    }
    if (problems->count == 0) return NULL;
    pjLog(fcFmt(c, "%s: error: %s", name, fgJoin(c, problems, "\n")));
    return fgJoin(c, problems, "\n");
}
/* pjPublish; `projects` NULL: the members that have publishing on */
static FcList* pjPublish(FcCtx* c, PjOut* po, PjWorkspace* w, FcList* projects, const PjPublishOptions* options, const char* prelude, const char* storeRoot, bool* ok) {
    FcList* order = pjBuildOrder(w);
    FcList* asked = fcListNew(c);
    FcList* ordered = fcListNew(c);
    FcList* failed = fcListNew(c);
    FcList* results = fcListNew(c);
    int i, k, published = 0, failures = 0, skipped = 0, upToDate = 0;
    FcList* doneFolders = fcListNew(c);
    FcBuf summary = {0};
    bool anyNative = false;
    PjPublishRun run;
    const char* assetError = NULL;
    bool assetsDone = !w->solution, packs = false;
    run.projects = ordered; run.files = fcDictNew(c, FC_KEY_STR); run.folders = fcListNew(c); run.shared = fcListNew(c);
    if (projects) { for (i = 0; i < projects->count; i++) if (!pjInList(asked, projects->items[i])) fcListAdd(c, asked, projects->items[i]); }
    else for (i = 0; i < order->count; i++) { PjLoaded* p = (PjLoaded*)order->items[i]; if (pjPublishes(p->project)) fcListAdd(c, asked, p); }
    /* (an installer alone: what it packs first) */
    for (i = 0; i < asked->count; i++) if (w->solution && pjPublishRank(((PjLoaded*)asked->items[i])->project) == 2) packs = true;
    for (i = 0; projects && packs && i < order->count; i++) {
        PjLoaded* p = (PjLoaded*)order->items[i];
        if (pjPublishes(p->project) && pjPublishRank(p->project) < 2 && !pjInList(asked, p)) fcListAdd(c, asked, p);
    }
    for (k = 0; k < 3; k++)
        for (i = 0; i < order->count; i++) if (pjInList(asked, order->items[i]) && pjPublishRank(((PjLoaded*)order->items[i])->project) == k) fcListAdd(c, ordered, order->items[i]);
    for (i = 0; i < asked->count; i++) if (!pjInList(order, asked->items[i])) fcListAdd(c, ordered, asked->items[i]);
    if (options->quick >= 0) pjLog(fcFmt(c, "%s: a quick publish for tests, not a release - the native programs are built without full optimisation.", nbQuickLabel(c, options->quick, NULL)));
    for (i = 0; i < ordered->count; i++) {
        PjLoaded* project = (PjLoaded*)ordered->items[i];
        FcList* refs;
        PjLoaded* broken = NULL;
        PjPublishResult* one;
        const char* why = NULL;
        int rank = w->solution ? pjPublishRank(project->project) : 0;
        if (rank == 2 && !assetsDone) { assetsDone = true; assetError = pjPublishSolutionAssets(c, w, &run); }
        pjLog(fcFmt(c, "------ Publish %d/%d: %s ------", i + 1, ordered->count, project->project->name));
        if (!pjPublishes(project->project) && !options->includeDisabled) {
            pjLog(fcFmt(c, "%s: skipped - publishing is off (Project Properties > Publish).", project->project->name));
            one = (PjPublishResult*)fcAlloc(c, sizeof *one);
            one->project = project; one->skipped = true; one->folders = fcListNew(c); one->diagnostics = fcListNew(c);
            fcListAdd(c, results, one);
            continue;
        }
        refs = pjReferencedProjects(w, project);
        for (k = 0; k < refs->count && !broken; k++) if (pjInList(failed, refs->items[k])) broken = (PjLoaded*)refs->items[k];
        if (broken) why = fcFmt(c, "the library %s it references did not publish", broken->project->name);
        else if (rank == 2) {
            for (k = 0; k < failed->count && !why; k++)
                if (pjPublishRank(((PjLoaded*)failed->items[k])->project) < 2) why = fcFmt(c, "%s did not publish, the installer would lack it", ((PjLoaded*)failed->items[k])->project->name);
            if (!why && assetError) why = fcFmt(c, "the assets of the solution did not publish, the installer would lack them: %s", assetError);
        }
        if (why) {
            fcListAdd(c, failed, project);
            pjLog(fcFmt(c, "%s: skipped - %s.", project->project->name, why));
            one = (PjPublishResult*)fcAlloc(c, sizeof *one);
            one->project = project; one->skipped = true; one->error = why; one->folders = fcListNew(c); one->diagnostics = fcListNew(c);
            fcListAdd(c, results, one);
            continue;
        }
        one = pjPublishOne(c, po, w, &run, project, options, prelude, storeRoot);
        if (!one->ok) fcListAdd(c, failed, project);
        fcListAdd(c, results, one);
    }
    if (!assetsDone) assetError = pjPublishSolutionAssets(c, w, &run);
    /* the summary */
    *ok = !assetError;
    for (i = 0; i < results->count; i++) {
        PjPublishResult* r = (PjPublishResult*)results->items[i];
        if (r->ok) {
            published++;
            if (r->upToDate) upToDate++;
            for (k = 0; k < r->folders->count; k++) if (!fcListHasStr(doneFolders, (const char*)r->folders->items[k])) fcListAdd(c, doneFolders, r->folders->items[k]);
        }
        else if (!r->skipped) failures++;
        if (r->skipped) skipped++;
        if (!(r->ok || (r->skipped && !r->error))) *ok = false;
        if (r->engine && streq0(r->engine, "native")) anyNative = true;
    }
    fcBufFmt(&summary, "%d project%s published", published, published == 1 ? "" : "s");
    if (doneFolders->count > 0) fcBufFmt(&summary, " to %s", fgJoin(c, doneFolders, ", "));
    if (upToDate > 0) fcBufFmt(&summary, " (%d up to date, not built again)", upToDate);
    if (failures > 0) fcBufFmt(&summary, ", %d failed", failures);
    if (skipped > 0) fcBufFmt(&summary, ", %d skipped", skipped);
    if (assetError) fcBufFmt(&summary, ", the assets of the solution are not published: %s", assetError);
    if (options->quick >= 0 && anyNative) fcBufFmt(&summary, " - %s, not for release", nbQuickLabel(c, options->quick, NULL));
    fcBufChar(&summary, '.');
    pjPublishSummary = fcBufDone(c, &summary);   /* (the end of the report, tools/report.c) */
    pjLog(fcFmt(c, "========== Publish: %s ==========", pjPublishSummary));
    return results;
}
