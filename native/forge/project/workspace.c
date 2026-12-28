/* native/forge/project/workspace.c - what is open of projects and what a build of one needs: the workspace (a project or solution loaded with the projects it
 * refers to, found by name, the start project, the build order), the build plan (the sources of a project and of its libraries, generated ones included,
 * the order of the libraries, the merged settings), the natives of a project, the content files copied next to a program, the targets it is published
 * for, and what a build asks (which project, the version of a package, the path of a package file). */

enum { PJ_COPY_ASSET, PJ_COPY_PROGRAM, PJ_COPY_LIBRARY, PJ_COPY_DESKTOP };   /* (what a publish says of its files; the files with the action asset: 0) */
typedef struct PjCopyItem { const char* source; const char* relativePath; bool always; int kind; } PjCopyItem;
typedef struct PjLoaded {
    PjProject* project; bool inSolution;
    FcList* files; FcList* problems; FcList* testFiles; FcList* contentFiles; FcList* folders; PjFolderMap* folderMap;
    FcList* copyFiles /* PjCopyItem* */; FcList* ignoredFiles; FcDict* fileSet;
    FcList* items;            /* PjItem*: every file with its build action, by path */
    FcList* win32Resources;   /* the .rc and .res files with the action build (full paths): linked into a program for Windows */
    FcList* notes;            /* what a build says about files that lie where they are not built (a line each) */
} PjLoaded;
typedef struct PjWorkspace { FcCtx* c; FcDict* byPath; FcList* all /* PjLoaded*, the order of byPath */; FcList* members; PjSolution* solution; } PjWorkspace;

/* a fire source in a folder of the output that no build made: the folders `out/` and `pub/` of a project were ordinary ones before they got their meaning.
 * NULL: none. What forge writes itself is not looked at: out/debug/, out/natives-.../, out/<target>.../, a folder of a publish. */
static const char* pjSourceInOutput(FcCtx* c, const char* dir, const char* rel, int depth, int* left) {
    FcList* files = fcListNew(c);
    FcList* subs = fcListNew(c);
    const char* found = NULL;
    int i, k;
    if (depth > 6 || pjIsPublishFolder(c, dir)) return NULL;
    pjEnumerate(c, dir, files, subs);
    for (i = 0; i < files->count && *left > 0; i++, (*left)--)
        if (pjIsSourceFile(c, (const char*)files->items[i])) return fcFmt(c, "%s/%s", rel, (const char*)files->items[i]);
    for (i = 0; i < subs->count && *left > 0 && !found; i++) {
        const char* name = (const char*)subs->items[i];
        bool ours = false;
        struct stat st;
        if (depth == 0) {
            ours = pjIEq(name, "debug") || pjIEq(name, "packages") || fcStartsWith(name, "natives-");
            for (k = 0; k < (int)(sizeof fgTargets / sizeof fgTargets[0]) && !ours; k++) {
                size_t n = strlen(fgTargets[k].name);
                ours = strncmp(name, fgTargets[k].name, n) == 0 && (!name[n] || name[n] == '-');
            }
        }
        if (ours || pjIsHiddenName(name)) continue;
        if (lstat(nbCombine(c, dir, name), &st) == 0 && S_ISLNK(st.st_mode)) continue;
        if (pjHasFileWith(c, nbCombine(c, dir, name), ".fireproj")) continue;
        found = pjSourceInOutput(c, nbCombine(c, dir, name), fcFmt(c, "%s/%s", rel, name), depth + 1, left);
    }
    return found;
}
static void pjRefresh(FcCtx* c, PjLoaded* l) {
    PjProject* p = l->project;
    FcList* problems = pjProjectValidate(c, p);
    PjFolderMap* map = pjFolderMapScan(c, p);
    FcList* tests;
    int i;
    l->folderMap = map;
    l->files = pjResolveFiles(c, p, problems, false, map);
    l->fileSet = fcDictNew(c, FC_KEY_STR);
    for (i = 0; i < l->files->count; i++) fcSetAdd(l->fileSet, l->files->items[i]);
    tests = pjResolveFiles(c, p, NULL, true, map);
    l->testFiles = fcListNew(c);
    for (i = 0; i < tests->count; i++) if (!fcDictHas(l->fileSet, tests->items[i])) fcListAdd(c, l->testFiles, tests->items[i]);
    l->problems = problems;
    l->contentFiles = pjContentFiles(c, map, l->files);
    l->folders = pjFolders(c, map);
    l->copyFiles = fcListNew(c);
    l->ignoredFiles = fcListNew(c);
    l->win32Resources = fcListNew(c);
    l->notes = fcListNew(c);
    for (i = 0; i < 2 && p->directory; i++) {
        const char* name = i ? "pub" : "out";
        const PjFolderInfo* f = (const PjFolderInfo*)fcDictGet(map->folders, name);
        int left = 2000;   /* (files looked at) */
        const char* source = f && f->reason == PJ_FR_BUILDOUTPUT && !f->entry /* (a .gitignore: it was none before either) */ ? pjSourceInOutput(c, nbCombine(c, p->directory, name), name, 0, &left) : NULL;
        if (source) fcListAdd(c, l->notes, (void*)fcFmt(c, "'%s' is not compiled: the folder '%s' is for what forge %s, never for sources (rename the folder).", source, name, i ? "publishes" : "builds"));
    }
    l->items = pjItems(c, p, map);
    for (i = 0; i < l->items->count; i++) {
        const PjItem* it = (const PjItem*)l->items->items[i];
        const char* name = pjFileName(it->path);
        const char* ext = pjExtension(c, name);
        const char* file;
        if (name[0] == '.' || pjIEq(ext, ".fireproj") || pjIEq(ext, ".firesln")) continue;
        file = pjFull(c, it->path, p->directory);
        if (it->action == PJ_ACT_ASSET) {
            PjCopyItem* item = (PjCopyItem*)fcAlloc(c, sizeof *item);
            item->source = file; item->relativePath = it->path; item->always = it->always;
            fcListAdd(c, l->copyFiles, item);
        } else if (it->action == PJ_ACT_IGNORE && (it->by == PJ_BY_ENTRY || it->by == PJ_BY_PATTERN) && l->ignoredFiles->count < 5000) fcListAdd(c, l->ignoredFiles, (void*)file);
        else if (it->win32 && !it->includedBy) fcListAdd(c, l->win32Resources, (void*)file);
        else if (it->action == PJ_ACT_IGNORE && it->by == PJ_BY_TYPE && fcStartsWith(it->path, "native/") && pjIsSourceFile(c, name))
            fcListAdd(c, l->notes, (void*)fcFmt(c, "'%s' is not compiled: the folder 'native' holds C and C++ (\"%s\": \"build\" in buildActions compiles it).", it->path, it->path));
        else if (it->action == PJ_ACT_AUTOMATION && it->by == PJ_BY_BUILTIN && l->notes->count < 100 && (pjIEq(ext, ".fire") || pjIEq(ext, ".script") || pjIEq(ext, ".fxml")) && !p->automation
            && !nbFileExists(nbCombine(c, p->directory, "automation/build.fire")) && !nbFileExists(nbCombine(c, p->directory, "automation/publish.fire")))
            fcListAdd(c, l->notes, (void*)fcFmt(c, "'%s' is not part of the program: the folder 'automation' is for scripts and the simulation (\"%s\": \"build\" in buildActions compiles it).", it->path, it->path));
    }
}
/* pjBuildContentFiles: the content that counts for whether a program is up to date: not the files of undecided folders and not those of the scripts */
static FcList* pjBuildContentFiles(FcCtx* c, const PjLoaded* l) {
    FcList* r = fcListNew(c);
    int i;
    for (i = 0; i < l->contentFiles->count; i++)
        {
            const char* rel = pjRelative(c, l->project->directory, (const char*)l->contentFiles->items[i]);
            if (pjFolderStateOfFile(c, l->folderMap, rel) != PJ_FS_UNDECIDED && pjItemOf(c, l->project, l->folderMap, rel)->action != PJ_ACT_AUTOMATION) fcListAdd(c, r, l->contentFiles->items[i]);
        }
    return r;
}

/* the generators of the libraries a project references (over other libraries): their project files are read, not loaded into the workspace */
static void pjRegisterReferencedGenerators(PjWorkspace* w, const PjProject* p, int depth) {
    FcCtx* c = w->c;
    int i;
    if (depth > 16) return;
    for (i = 0; i < p->references->count; i++) {
        const PjReference* r = (const PjReference*)p->references->items[i];
        const char* path;
        PjProject* volatile target = NULL;
        if (!pjRefIsProject(r)) continue;
        path = pjFull(c, pjReplaceChar(c, r->project, '\\', '/'), p->directory);
        if (fcDictHas(w->byPath, path) || !nbFileExists(path)) continue;
        FC_TRY(c) {
            target = pjProjectLoad(c, path);
        } FC_CATCH(c) {
            if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
        } FC_END_TRY;
        if (!target) continue;
        gxRegisterProject(target);
        pjRegisterReferencedGenerators(w, target, depth + 1);
    }
}
static PjLoaded* pjLoadProject(PjWorkspace* w, const char* path, bool inSolution) {
    FcCtx* c = w->c;
    const char* full = pjFull(c, path, ".");
    PjLoaded* l = (PjLoaded*)fcDictGet(w->byPath, full);
    if (l) { if (inSolution) l->inSolution = true; return l; }
    l = (PjLoaded*)fcAlloc(c, sizeof *l);
    l->project = pjProjectLoad(c, full);
    l->inSolution = inSolution;
    /* its generators and those of the libraries it references (tools/generate.c) are known before its files are: they decide which files are sources */
    gxRegisterProject(l->project);
    pjRegisterReferencedGenerators(w, l->project, 0);
    pjRefresh(c, l);
    fcDictPut(w->byPath, full, l);
    fcListAdd(c, w->all, l);
    return l;
}
static PjWorkspace* pjWorkspaceOpen(FcCtx* c, const char* path) {
    PjWorkspace* w = (PjWorkspace*)fcAlloc(c, sizeof *w);
    const char* full = pjFull(c, path, ".");
    const char* ext = pjExtension(c, full);
    int i, k;
    w->c = c;
    w->byPath = fcDictNew(c, FC_KEY_STR);
    w->all = fcListNew(c);
    w->members = fcListNew(c);
    if (pjIEq(ext, ".firesln")) {
        w->solution = pjSolutionLoad(c, full);
        for (i = 0; i < w->solution->projects->count; i++) {
            const char* rel = (const char*)w->solution->projects->items[i];
            PjLoaded* p = pjLoadProject(w, pjFull(c, pjReplaceChar(c, rel ? rel : "", '\\', '/'), w->solution->directory), true);
            bool have = false;
            for (k = 0; k < w->members->count; k++) if (w->members->items[k] == p) have = true;
            if (!have) fcListAdd(c, w->members, p);
        }
    } else if (pjIEq(ext, ".fireproj")) fcListAdd(c, w->members, pjLoadProject(w, full, true));
    else pjThrow(c, fcFmt(c, "'%s' is neither a solution (.firesln) nor a project (.fireproj).", pjFileName(full)));
    return w;
}
static PjLoaded* pjFindByName(PjWorkspace* w, const char* name) {
    int i;
    for (i = 0; i < w->members->count; i++) if (pjIEq(((PjLoaded*)w->members->items[i])->project->name, name)) return (PjLoaded*)w->members->items[i];
    return NULL;
}
static PjLoaded* pjStartup(PjWorkspace* w) {
    PjLoaded* named;
    int i;
    if (w->solution && w->solution->startup && (named = pjFindByName(w, w->solution->startup)) != NULL) return named;
    for (i = 0; i < w->members->count; i++) if (((PjLoaded*)w->members->items[i])->project->type == PJ_EXE) return (PjLoaded*)w->members->items[i];
    return w->members->count > 0 ? (PjLoaded*)w->members->items[0] : NULL;
}
/* the files beside the projects of a solution that have a build action: `asset`, `automation`, and `ignore` where an entry says so. Nothing beside the projects is
 * compiled, so `build` and `native` are none. The folder of the solution is only looked through when it has entries or a folder automation/,
 * and then only the folders these name (pjSolutionNames); `folders` (may be NULL): what was looked through. */
static FcList* pjSolutionItems(PjWorkspace* w, FcList* problems, PjFolderMap** folders) {
    FcCtx* c = w->c;
    const PjSolution* s = w->solution;
    FcList* r = fcListNew(c);
    PjProject p;
    PjFolderMap* map;
    FcList* all;
    bool shared = false;   /* (a project has the same folder: its files are its own, but for those the solution names) */
    int i;
    if (!s) return r;
    if (problems) {
        pjActionsValidate(c, s->buildActionKeys, s->buildActionValues, problems);
        pjAutomationValidate(c, s->automation, problems);
        for (i = 0; s->buildActionKeys && i < s->buildActionKeys->count; i++) {
            const char* key = (const char*)s->buildActionKeys->items[i];
            int action = pjActionParse(c, (const char*)s->buildActionValues->items[i], NULL);
            if ((action == PJ_ACT_BUILD || action == PJ_ACT_NATIVE) && !fcEndsWith(key, "/") && !pjIsPattern(key))
                fcListAdd(c, problems, (void*)fcFmt(c, "buildActions: '%s' is not compiled: a solution builds its projects, not the files beside them.", key));
        }
    }
    for (i = 0; i < w->members->count; i++) if (streq0(((const PjLoaded*)w->members->items[i])->project->directory, s->directory)) shared = true;
    if (!s->buildActionKeys && (shared || !nbDirExists(nbCombine(c, s->directory, "automation")))) return r;
    memset(&p, 0, sizeof p);
    p.format = 1; p.name = s->name; p.type = PJ_LIBRARY; p.syncGitignore = -1; p.serializable = -1; p.notes = s->notes;
    p.files = fcListNew(c); p.exclude = fcListNew(c); p.references = fcListNew(c);
    p.buildActionKeys = s->buildActionKeys; p.buildActionValues = s->buildActionValues;
    p.filePath = s->filePath; p.directory = s->directory;
    map = pjFolderMapOf(c, &p, true);
    if (folders) *folders = map;
    all = pjItems(c, &p, map);
    for (i = 0; i < all->count; i++) {
        PjItem* it = (PjItem*)all->items[i];
        const char* name = pjFileName(it->path);
        bool own = it->by == PJ_BY_ENTRY || it->by == PJ_BY_PATTERN || it->by == PJ_BY_FOLDER;
        if (name[0] == '.' || pjIEq(pjExtension(c, name), ".fireproj") || pjIEq(pjExtension(c, name), ".firesln")) continue;
        if (it->action == PJ_ACT_BUILD || it->action == PJ_ACT_NATIVE || (shared && !own) || (it->action == PJ_ACT_IGNORE && !own)) continue;
        fcListAdd(c, r, it);
    }
    return r;
}
/* the assets of the solution: they go into the publish folder its programs share */
static FcList* pjSolutionAssets(PjWorkspace* w, FcList* problems) {
    FcCtx* c = w->c;
    FcList* items = pjSolutionItems(w, problems, NULL);
    FcList* r = fcListNew(c);
    int i;
    for (i = 0; i < items->count; i++) {
        const PjItem* it = (const PjItem*)items->items[i];
        PjCopyItem* item;
        if (it->action != PJ_ACT_ASSET) continue;
        item = (PjCopyItem*)fcAlloc(c, sizeof *item);
        item->source = pjFull(c, it->path, w->solution->directory); item->relativePath = it->path; item->always = it->always;
        fcListAdd(c, r, item);
    }
    return r;
}
/* ReferencedProjects: a reference whose file cannot be read is left out */
static FcList* pjReferencedProjects(PjWorkspace* w, PjLoaded* project) {
    FcCtx* c = w->c;
    FcList* result = fcListNew(c);
    int i;
    for (i = 0; i < project->project->references->count; i++) {
        const PjReference* r = (const PjReference*)project->project->references->items[i];
        const char* path;
        if (!pjRefIsProject(r)) continue;
        path = pjFull(c, pjReplaceChar(c, r->project, '\\', '/'), project->project->directory);
        if (!nbFileExists(path)) continue;
        FC_TRY(c) {
            fcListAdd(c, result, pjLoadProject(w, path, false));
        } FC_CATCH(c) {
            if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
        } FC_END_TRY;
    }
    return result;
}
/* ---- the scripts of a project or a solution (`automation`, docs/tools/automation.md) ---- */
typedef struct PjScripts {
    const char* build; const char* publish;   /* the scripts forge runs (full paths; NULL: none) */
    FcList* files;                            /* every file with the action automation (full paths): the classes of the scripts, the circuits and boards of the simulation */
    FcList* problems;                         /* a script that is named and is not there, or is part of the program */
} PjScripts;
static PjScripts pjScriptsOf(FcCtx* c, const char* directory, const PjAutomation* a, const FcList* items) {
    PjScripts r;
    int i, k;
    memset(&r, 0, sizeof r);
    r.files = fcListNew(c);
    r.problems = fcListNew(c);
    for (i = 0; i < items->count; i++) {
        const PjItem* it = (const PjItem*)items->items[i];
        if (it->action == PJ_ACT_AUTOMATION && pjFileName(it->path)[0] != '.') fcListAdd(c, r.files, (void*)pjFull(c, it->path, directory));
    }
    for (k = 0; k < 2; k++) {
        const char* named = !a ? NULL : k ? a->publish : a->build;
        const char* key = k ? "publish" : "build";
        const char* rel = named ? pjReplaceChar(c, named, '\\', '/') : fcFmt(c, "automation/%s.fire", key);
        const char* file = pjFull(c, rel, directory);
        bool part = false, script = false;
        if (named && !*named) continue;
        for (i = 0; i < items->count; i++) {
            const PjItem* it = (const PjItem*)items->items[i];
            if (!streq0(pjFull(c, it->path, directory), file)) continue;
            script = it->action == PJ_ACT_AUTOMATION;
            part = it->action == PJ_ACT_BUILD;
        }
        if (named && !nbFileExists(file)) { fcListAdd(c, r.problems, (void*)fcFmt(c, "automation.%s: the script '%s' does not exist.", key, named)); continue; }
        if (named && part) { fcListAdd(c, r.problems, (void*)fcFmt(c, "automation.%s: '%s' is part of the program (\"%s\": \"automation\" in buildActions makes it a script).", key, named, rel)); continue; }
        if (!script && !(named && nbFileExists(file))) continue;
        if (k) r.publish = file; else r.build = file;
    }
    return r;
}

typedef struct PjOrder { PjWorkspace* w; FcList* ordered; FcDict* done; FcDict* visiting; } PjOrder;
static bool pjIsMember(PjWorkspace* w, PjLoaded* p) { int i; for (i = 0; i < w->members->count; i++) if (w->members->items[i] == p) return true; return false; }
static void pjOrderVisit(PjOrder* o, PjLoaded* p) {
    FcList* deps;
    int i;
    if (fcDictHas(o->done, p) || !fcSetAdd(o->visiting, p)) return;
    deps = pjReferencedProjects(o->w, p);
    for (i = 0; i < deps->count; i++) pjOrderVisit(o, (PjLoaded*)deps->items[i]);
    fcDictRemove(o->visiting, p);
    fcSetAdd(o->done, p);
    if (pjIsMember(o->w, p)) fcListAdd(o->w->c, o->ordered, p);
}
static FcList* pjBuildOrder(PjWorkspace* w) {
    PjOrder o;
    FcList* members = fcListCopy(w->c, w->members);
    int i;
    o.w = w; o.ordered = fcListNew(w->c); o.done = fcDictNew(w->c, FC_KEY_PTR); o.visiting = fcDictNew(w->c, FC_KEY_PTR);
    for (i = 0; i < members->count; i++) pjOrderVisit(&o, (PjLoaded*)members->items[i]);
    return o.ordered;
}

/* ---- ProjectNatives ---- */
typedef struct PjNativePart { const char* importName; const char* projectName; const char* directory; const char* projectFile; PkNative* native; } PjNativePart;
static bool pjIsWordUnit8(uint16_t u) { return fcIsLetterOrDigit(u) || u == '_'; }
/* Discover: `inline Value name(Value a, ...)` at the start of a line, comments taken out first */
static FcList* pjDiscover(FcCtx* c, const char* cppText) {
    FcList* result = fcListNew(c);
    FcBuf b = {0};
    const char* p;
    const char* text;
    size_t n, i;
    fcBufStr(&b, "");
    for (p = cppText; *p;) {
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; }
        if (p[0] == '/' && p[1] == '*') {
            const char* end = strstr(p + 2, "*/");
            if (end) { p = end + 2; continue; }
        }
        fcBufChar(&b, *p++);
    }
    text = fcBufDone(c, &b);
    n = strlen(text);
    for (i = 0; i < n;) {
        const char* s = text + i;
        const char* q = s;
        const char* nameStart;
        const char* name;
        const char* params;
        const char* close;
        FcList* parts;
        FcList* parameters;
        bool needsList = false, ok = true;
        int arguments, k;
        /* (the start of a line) */
        if (i > 0 && text[i - 1] != '\n') { i++; continue; }
        while (*q == ' ' || *q == '\t') q++;
        if (fcStartsWith(q, "static") && (q[6] == ' ' || q[6] == '\t')) { const char* r = q + 6; while (*r == ' ' || *r == '\t') r++; if (fcStartsWith(r, "inline")) q = r; }
        if (!(fcStartsWith(q, "inline") && (q[6] == ' ' || q[6] == '\t'))) { i++; continue; }
        q += 6; while (*q == ' ' || *q == '\t') q++;
        if (!(fcStartsWith(q, "Value") && (q[5] == ' ' || q[5] == '\t'))) { i++; continue; }
        q += 5; while (*q == ' ' || *q == '\t') q++;
        nameStart = q;
        while (*q) { const unsigned char* u = (const unsigned char*)q; uint16_t ch = fc8Next(&u); if (!pjIsWordUnit8(ch)) break; q = (const char*)u; }
        if (q == nameStart) { i++; continue; }
        name = fcStrN(c, nameStart, (size_t)(q - nameStart));
        while (*q == ' ' || *q == '\t') q++;
        if (*q != '(') { i++; continue; }
        params = q + 1;
        close = strchr(params, ')');
        if (!close) { i++; continue; }
        i = (size_t)(close + 1 - text);
        parts = fgSplit(c, fcStrN(c, params, (size_t)(close - params)), ',');
        parameters = fcListNew(c);
        for (k = 0; k < parts->count; k++) {
            const char* t = pjTrim(c, (const char*)parts->items[k]);
            if (*t && !streq0(t, "void")) fcListAdd(c, parameters, (void*)t);
        }
        if (parameters->count > 0) {
            /* \bOwnList\s*\* in the last one */
            const char* last = (const char*)parameters->items[parameters->count - 1];
            const char* at;
            for (at = strstr(last, "OwnList"); at; at = strstr(at + 1, "OwnList")) {
                const char* r = at + 7;
                bool boundary = at == last || !pjIsWordUnit8((uint16_t)(unsigned char)at[-1]);
                while (*r == ' ' || *r == '\t' || *r == '\n' || *r == '\r' || *r == '\f' || *r == '\v') r++;
                if (boundary && *r == '*') { needsList = true; break; }
            }
        }
        arguments = parameters->count - (needsList ? 1 : 0);
        for (k = 0; k < arguments; k++) {
            const char* t = (const char*)parameters->items[k];
            if (!(fcStartsWith(t, "Value") && !pjIsWordUnit8((uint16_t)(unsigned char)t[5]))) ok = false;
        }
        if (!ok) continue;
        {
            FgPkgFn* f = (FgPkgFn*)fcAlloc(c, sizeof *f);
            f->name = fcFmt(c, "__%s", name); f->arguments = arguments; f->cpp = name; f->needsList = needsList; f->returnsReference = needsList;
            fcListAdd(c, result, f);
        }
    }
    return result;
}
static int pjHeaderRank(FcCtx* c, const char* path) {
    const char* ext = pjExtension(c, path);
    return pjIEq(ext, ".h") || pjIEq(ext, ".hpp") || pjIEq(ext, ".hh") || pjIEq(ext, ".hxx") ? 0 : 1;
}
static FgSrcList* pjExpandOrdered(FcCtx* c, const char* dir, const FgSrcList* entries, FcList* problems, PjRank rank) {
    FcList* from = fcListNew(c);
    FcList* files = pjExpand(c, dir, entries->files, problems, rank, from);
    FgSrcList* result = pkSrcListNew(c);
    int i;
    for (i = 0; i < files->count; i++) pkSrcAdd(c, result, (const char*)files->items[i], fgSrcOrderOf(entries, (const char*)entries->files->items[FC_VALI(from->items[i])]));
    return result;
}
static PjNativePart* pjNativesResolve(FcCtx* c, const PjLoaded* project, FcList* problems) {
    const PjNative* n = project->project->native;
    const char* dir = project->project->directory;
    FcList* found = fcListNew(c);
    PkNative* native;
    FgSrcList* defaults;
    FcDict* explicitCpp = fcDictNew(c, FC_KEY_STR);
    FcList* files = fcListNew(c);
    PjNativePart* part;
    int i, k;
    if (!n) return NULL;
    native = pkNativeNew(c);
    native->reset = n->reset;
    native->m.language = n->language;
    native->m.isC = n->language && streq0(n->language, "c");
    native->m.threadSafe = n->threadSafe == 1;
    native->m.capability = n->capability;
    if (n->sources || pjLegacyRules) {
        defaults = pkSrcListNew(c);
        pkSrcAdd(c, defaults, "native/**/*.{h,hpp,hh,c,cc,cpp,cxx}", INT_MIN);
        native->m.sources = pjExpandOrdered(c, dir, n->sources ? n->sources : defaults, found, n->sources ? NULL : pjHeaderRank);
    } else {
        /* the files with the action native: the headers first, then by path */
        FcList* rels = fcListNew(c);
        for (i = 0; i < project->items->count; i++) { const PjItem* it = (const PjItem*)project->items->items[i]; if (it->action == PJ_ACT_NATIVE) fcListAdd(c, rels, (void*)it->path); }
        pjExpandRank = pjHeaderRank; pjExpandCtx = c;
        pjStableSort(rels, pjCmpExpandOrder);
        pjExpandRank = NULL;
        native->m.sources = pkSrcListNew(c);
        for (i = 0; i < rels->count; i++) pkSrcAdd(c, native->m.sources, pjFull(c, (const char*)rels->items[i], dir), INT_MIN);
    }
    if (n->platformSources)
        for (i = 0; i < n->platformSources->count; i++) {
            FgKeyed* from = (FgKeyed*)n->platformSources->items[i];
            FgKeyed* to = (FgKeyed*)fcAlloc(c, sizeof *to);
            to->key = from->key;
            to->value = pjExpandOrdered(c, dir, (const FgSrcList*)from->value, found, NULL);
            fcListAdd(c, native->m.platformSources, to);
        }
    if (n->platforms) for (i = 0; i < n->platforms->count; i++) fcListAdd(c, native->m.platforms, n->platforms->items[i]);
    if (n->linkLibraries) for (i = 0; i < n->linkLibraries->count; i++) fcListAdd(c, native->m.linkLibraries, n->linkLibraries->items[i]);
    if (n->exceptions) for (i = 0; i < n->exceptions->count; i++) fcListAdd(c, native->m.exceptions, n->exceptions->items[i]);
    if (n->bridge) for (i = 0; i < n->bridge->count; i++) fcListAdd(c, native->m.bridge, n->bridge->items[i]);
    if (n->uses) for (i = 0; i < n->uses->count; i++) fcListAdd(c, native->m.uses, n->uses->items[i]);
    if (n->headers) { FgSrcList* h = pjExpandOrdered(c, dir, n->headers, found, NULL); for (i = 0; i < h->files->count; i++) fcListAdd(c, native->m.headers, h->files->items[i]); }
    if (n->units) { FgSrcList* u = pjExpandOrdered(c, dir, n->units, found, NULL); for (i = 0; i < u->files->count; i++) fcListAdd(c, native->m.units, u->files->items[i]); }
    for (i = 0; i < found->count; i++) if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s: native: %s", project->project->name, (const char*)found->items[i]));
    if (native->m.sources->files->count == 0 && native->m.platformSources->count == 0 && problems)
        fcListAdd(c, problems, (void*)fcFmt(c, "%s: the project has a native part but no C++ files (put them into the folder 'native').", project->project->name));
    if (n->functions) for (i = 0; i < n->functions->count; i++) { fcSetAdd(explicitCpp, fgPkgFnSymbol((FgPkgFn*)n->functions->items[i])); fcListAdd(c, native->m.functions, n->functions->items[i]); }
    if (n->discover != 0) {
        for (i = 0; i < native->m.sources->files->count; i++) fcListAdd(c, files, native->m.sources->files->items[i]);
        for (i = 0; i < native->m.platformSources->count; i++) { FgSrcList* l = (FgSrcList*)((FgKeyed*)native->m.platformSources->items[i])->value; for (k = 0; k < l->files->count; k++) fcListAdd(c, files, l->files->items[k]); }
    }
    for (i = 0; i < files->count; i++) {
        const char* file = (const char*)files->items[i];
        const char* text = pjReadAllText(c, file);
        FcList* fns;
        if (!text) { if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s: cannot read '%s': the file does not exist or cannot be opened.", project->project->name, file)); continue; }
        fns = pjDiscover(c, text);
        for (k = 0; k < fns->count; k++) {
            FgPkgFn* f = (FgPkgFn*)fns->items[k];
            int m;
            bool have = false;
            if (native->m.isC) { f->cfn = f->cpp; f->cpp = ""; }
            for (m = 0; m < native->m.functions->count; m++) if (streq0(((FgPkgFn*)native->m.functions->items[m])->name, f->name)) have = true;
            if (!fcDictHas(explicitCpp, fgPkgFnSymbol(f)) && !have) fcListAdd(c, native->m.functions, f);
        }
    }
    part = (PjNativePart*)fcAlloc(c, sizeof *part);
    part->importName = pjImportName(c, project->project);
    part->projectName = project->project->name;
    part->directory = dir;
    part->projectFile = project->project->filePath;
    part->native = native;
    return part;
}

/* ---- BuildPlan ---- */
typedef struct PjSource { const char* path; const char* text; const char* projectName; FcList* warnings /* FcDiagnostic*: the warnings of the markup file the text was made from (docs/tools/errors.md E8053); NULL: none */; } PjSource;
typedef struct PjLibrary { const char* importName; PjLoaded* project; FcList* sources /* PjSource* */; FcList* requires; FcList* packages /* PjReference* */; PjSettings* settings; PjNativePart* native; } PjLibrary;
typedef struct PjPlan { const char* entryFile;   /* a script (tools/automation.c): its file, the only source with statements at the top level; NULL: a project */
    PjLoaded* project; FcList* sources; FcList* libraries /* PjLibrary*, the order of the dictionary */; FcList* packages; PjSettings* settings; FcList* errors; PjNativePart* native;
    /* (tools/commands.c) no project: the sources of the command line - 1 files (each named by its file name, from its folder),
     * 2 texts (unnamed, from baseFolder, else the current folder); 0: a project */
    int files; const char* baseFolder; } PjPlan;
static PjLibrary* pjPlanLibrary(const PjPlan* plan, const char* name) {
    int i;
    for (i = 0; i < plan->libraries->count; i++) if (pjIEq(((PjLibrary*)plan->libraries->items[i])->importName, name)) return (PjLibrary*)plan->libraries->items[i];
    return NULL;
}
/* NativeParts: the project's, then the libraries' */
static FcList* pjNativeParts(FcCtx* c, const PjPlan* plan) {
    FcList* r = fcListNew(c);
    int i;
    if (plan->native) fcListAdd(c, r, plan->native);
    for (i = 0; i < plan->libraries->count; i++) if (((PjLibrary*)plan->libraries->items[i])->native) fcListAdd(c, r, ((PjLibrary*)plan->libraries->items[i])->native);
    return r;
}
/* LibraryOrder: the libraries named and what they need, the needed ones first */
static void pjLibraryVisit(const PjPlan* plan, const char* name, FcList* ordered, FcDict* visited, FcCtx* c) {
    PjLibrary* lib = pjPlanLibrary(plan, name);
    int i;
    if (!lib || !fcSetAdd(visited, pjLower(c, lib->importName))) return;
    for (i = 0; i < lib->requires->count; i++) pjLibraryVisit(plan, (const char*)lib->requires->items[i], ordered, visited, c);
    fcListAdd(c, ordered, lib);
}
static FcList* pjLibraryOrder(FcCtx* c, const PjPlan* plan, const FcList* names) {
    FcList* ordered = fcListNew(c);
    FcDict* visited = fcDictNew(c, FC_KEY_STR);
    int i;
    for (i = 0; i < names->count; i++) pjLibraryVisit(plan, (const char*)names->items[i], ordered, visited, c);
    return ordered;
}
static PjSettings* pjMergeSettings(FcCtx* c, const PjLoaded* p, const PjWorkspace* w) {
    PjSettings* own = pjSettingsAbsolute(c, p->project->settings, p->project->directory);
    PjSettings* shared = w->solution && w->solution->settings ? pjSettingsAbsolute(c, w->solution->settings, w->solution->directory) : NULL;
    return pjSettingsMerge(c, own, shared);
}
/* TryReadSource: the text (a markup file: the script generated from it) */
static bool pjPlanNoGenerate;   /* (`forge plan --json`, project/plan.c: the plan names the sources and does not generate them) */
static PjSource* pjTryReadSource(FcCtx* c, const char* path, const char* projectName, FcList* errors, const char* prefix) {
    FcU16 t = {0};
    PjSource* volatile s = NULL;
    if (!nbFileExists(path) || !fcReadText(path, &t)) {
        fcListAdd(c, errors, (void*)fcFmt(c, "%sCannot read '%s': the file does not exist or cannot be opened.", prefix, path));
        return NULL;
    }
    FC_TRY(c) {
        PjSource* x = (PjSource*)fcAlloc(c, sizeof *x);
        x->path = path;
        fmbLastWarnings = NULL;
        x->text = pjIsMarkupFile(path) ? (pjPlanNoGenerate ? "" : fmGenerateScript(c, path, t.p, t.len)) : fc8FromU16(c, t.p, t.len);
        x->projectName = projectName;
        if (fmbLastWarnings && fmbLastWarnings->count > 0 && pjIsMarkupFile(path)) {
            int w;
            x->warnings = fcListNew(c);
            for (w = 0; w < fmbLastWarnings->count; w++) if (!fmMuted(c, (const FmDiag*)fmbLastWarnings->items[w])) fcListAdd(c, x->warnings, fmbWarningDiagnostic(c, pjFull(c, path, "."), (const FmDiag*)fmbLastWarnings->items[w]));
        }
        s = x;
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_MARKUP) { fcU16Free(&t); fcRethrow(c); }
        if (c->err.list && c->err.list->count > 0 && ((const FmDiag*)c->err.list->items[0])->code) {
            /* the problems of Bind: one error each, `file(line,column) E8034 message` */
            int i;
            for (i = 0; i < c->err.list->count; i++) if (!fmMuted(c, (const FmDiag*)c->err.list->items[i])) fcListAdd(c, errors, (void*)fcFmt(c, "%s%s%s", prefix, pjFileName(path), fmDiagText(c, (const FmDiag*)c->err.list->items[i])));
        } else
        fcListAdd(c, errors, (void*)fcFmt(c, "%s%s: %s", prefix, pjFileName(path), c->err.message));
    } FC_END_TRY;
    fcU16Free(&t);
    return s;
}
/* the warnings of the markup file a source was made from are the warnings of the build (`win.fxml(3,12): warning E8053: ...`: they do not stop it) */
static void pjCollectSourceWarnings(FcCtx* c, const PjSource* s) {
    int i;
    if (!c->collecting || !s->warnings) return;
    for (i = 0; i < s->warnings->count; i++) fcCollect(c, (FcDiagnostic*)s->warnings->items[i]);
}
/* the declarations a markup file is bound against (docs/ROADMAP_FXML.md phase 4: `<local:Toolbar>` is a class of the project): the sources of the project and of its libraries
 * - code and markup - with the text the files have; handed to Bind (markupbind.c) while the markup files are generated */
/* a file that is compiled: fire source, or markup (a generator turns it into source) */
static bool pjDeclarationSource(FcCtx* c, const char* path) { return pjIsSourceFile(c, path) || pjIsMarkupFile(path); }
static bool pjDeclarationFile(const char* path) {
    const char* dot = strrchr(path, '.');
    return dot && (pjIEq(dot, ".fire") || pjIEq(dot, ".script") || pjIEq(dot, ".fxml"));
}
static void pjContextAdd(FcCtx* c, FcList* sources, FcList* held, FcDict* seen, const FcList* files) {
    int i;
    for (i = 0; i < files->count; i++) {
        const char* path = (const char*)files->items[i];
        FcU16 t = {0};
        FcU16* keep;
        FmdSource* src;
        if (!pjDeclarationFile(path) || !fcSetAdd(seen, path)) continue;
        if (!nbFileExists(path) || !fcReadText(path, &t)) continue;
        keep = (FcU16*)malloc(sizeof *keep);
        *keep = t;
        fcListAdd(c, held, keep);
        src = (FmdSource*)fcAlloc(c, sizeof *src);
        src->path = path;
        src->text = t.p;
        src->len = t.len;
        fcListAdd(c, sources, src);
    }
}
/* the sources of `files`, in their order: first those that are no markup (pass 1: their text is read and the declarations are there), then the markup files, bound against
 * the declarations of `context` (the files of the project and of its libraries) */
/* the binding mode of the markup of a project (docs/ui/markup.md "Converters"): settings.markupBinding, else the type checking of the project (`--types` of the command line before settings.typeChecking) */
static int pjMarkupBindingOf(const PjSettings* s) {
    if (s && s->markupBinding) return pjIEq(s->markupBinding, "strict") ? 1 : 0;
    if (fcProcessTypes >= 0) return fcProcessTypes;
    return s && s->typeChecking && pjIEq(s->typeChecking, "strict") ? 1 : 0;
}
static const char* pjStoreRoot;   /* the folder of the installed packages (tools/generate.c gxSetFolders): the sources of the classes a markup file can name */
static void pjPackageSources(FcCtx* c, FcList* sources, const FcList* specs, const char* storeRoot);   /* (linkplan.c) */
/* the package references of a project, and those of the libraries it needs, as the specs `pjPackageSources` takes */
static FcList* pjPackageSpecs(FcCtx* c, const FcList* references, const FcList* libraries) {
    FcList* r = fcListNew(c);
    int i, k;
    for (i = 0; references && i < references->count; i++) fcListAdd(c, r, (void*)((const PjReference*)references->items[i])->package);
    for (i = 0; libraries && i < libraries->count; i++) {
        const PjLibrary* lib = (const PjLibrary*)libraries->items[i];
        for (k = 0; k < lib->packages->count; k++) fcListAdd(c, r, (void*)((const PjReference*)lib->packages->items[k])->package);
    }
    return r;
}
static void pjReadSourcesIn(FcCtx* c, FcList* errors, const FcList* files, const char* projectName, const char* prefix, FcList* out, const FcList* context, const FcList* packages);
static void pjReadSources(FcCtx* c, FcList* errors, const FcList* files, const char* projectName, const char* prefix, FcList* out, const FcList* context, const PjSettings* settings, const FcList* packages) {
    int savedBinding = fmBindingDefault;
    FcList* savedNoWarn = c->noWarnNow;
    c->noWarnNow = settings ? settings->noWarn : NULL;   /* (the warnings of the markup and of the generators) */
    fmBindingDefault = pjMarkupBindingOf(settings);
    FC_TRY(c) {
        pjReadSourcesIn(c, errors, files, projectName, prefix, out, context, packages);
    } FC_CATCH(c) {
        fmBindingDefault = savedBinding;
        c->noWarnNow = savedNoWarn;
        fcRethrow(c);
    } FC_END_TRY;
    fmBindingDefault = savedBinding;
    c->noWarnNow = savedNoWarn;
}
static void pjReadSourcesIn(FcCtx* c, FcList* errors, const FcList* files, const char* projectName, const char* prefix, FcList* out, const FcList* context, const FcList* packages) {
    PjSource** slot = (PjSource**)fcAlloc(c, sizeof(PjSource*) * (size_t)(files->count + 1));
    bool anyMarkup = false;
    int i;
    for (i = 0; i < files->count; i++) {
        const char* path = (const char*)files->items[i];
        if (pjIsMarkupFile(path)) { if (fmIsUiMarkup(path)) anyMarkup = true; continue; }
        slot[i] = pjTryReadSource(c, path, projectName, errors, prefix);
    }
    if (anyMarkup && !pjPlanNoGenerate) {
        FcList* sources = fcListNew(c);
        FcList* held = fcListNew(c);
        FcList* old;
        pjContextAdd(c, sources, held, fcDictNew(c, FC_KEY_STR), context);
        if (packages && packages->count > 0) pjPackageSources(c, sources, packages, pjStoreRoot);   /* (the `[Markup]` classes of the installed packages: `<g:Gauge>`) */
        old = fmbSetContext(sources);
        FC_TRY(c) {
            for (i = 0; i < files->count; i++) if (pjIsMarkupFile((const char*)files->items[i])) slot[i] = pjTryReadSource(c, (const char*)files->items[i], projectName, errors, prefix);
        } FC_CATCH(c) {
            fmbSetContext(old);
            for (i = 0; i < held->count; i++) { fcU16Free((FcU16*)held->items[i]); free(held->items[i]); }
            fcRethrow(c);
        } FC_END_TRY;
        fmbSetContext(old);
        for (i = 0; i < held->count; i++) { fcU16Free((FcU16*)held->items[i]); free(held->items[i]); }
    } else
        for (i = 0; i < files->count; i++) if (pjIsMarkupFile((const char*)files->items[i])) slot[i] = pjTryReadSource(c, (const char*)files->items[i], projectName, errors, prefix);
    for (i = 0; i < files->count; i++) if (slot[i]) fcListAdd(c, out, slot[i]);
}
typedef struct PjPlanning { PjWorkspace* w; FcList* errors; FcList* libraries; FcDict* byProjectPath; FcList* stack; } PjPlanning;
static PjLoaded* pjReferenced(PjPlanning* x, PjLoaded* from, const PjReference* reference) {
    FcCtx* c = x->w->c;
    const char* path = pjFull(c, pjReplaceChar(c, reference->project, '\\', '/'), from->project->directory);
    PjLoaded* volatile target = NULL;
    int i;
    if (!nbFileExists(path)) { fcListAdd(c, x->errors, (void*)fcFmt(c, "%s: the referenced project '%s' does not exist.", from->project->name, reference->project)); return NULL; }
    FC_TRY(c) {
        target = pjLoadProject(x->w, path, false);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
        fcListAdd(c, x->errors, (void*)fcFmt(c, "%s: %s", from->project->name, c->err.message));
    } FC_END_TRY;
    if (!target) return NULL;
    for (i = 0; i < x->stack->count; i++)
        if (streq0(((PjLoaded*)x->stack->items[i])->project->filePath, target->project->filePath)) {
            FcList* names = fcListNew(c);
            int k;
            for (k = 0; k < x->stack->count; k++) fcListAdd(c, names, (void*)((PjLoaded*)x->stack->items[k])->project->name);
            fcListAdd(c, names, (void*)target->project->name);
            fcListAdd(c, x->errors, (void*)fcFmt(c, "The projects reference each other in a circle: %s.", fgJoin(c, names, " -> ")));
            return NULL;
        }
    if (target->project->type != PJ_LIBRARY) {
        fcListAdd(c, x->errors, (void*)fcFmt(c, "%s: '%s' is a program, only a library can be referenced (set \"type\": \"library\" in it).", from->project->name, target->project->name));
        return NULL;
    }
    return target;
}
static PjLibrary* pjPlanOf(PjPlanning* x, PjLoaded* lib) {
    FcCtx* c = x->w->c;
    PjLibrary* plan = (PjLibrary*)fcDictGet(x->byProjectPath, lib->project->filePath);
    PjLibrary* clash = NULL;
    int i;
    if (plan) return plan;
    pjRefresh(c, lib);
    for (i = 0; i < lib->problems->count; i++) fcListAdd(c, x->errors, (void*)fcFmt(c, "%s: %s", lib->project->name, (const char*)lib->problems->items[i]));
    plan = (PjLibrary*)fcAlloc(c, sizeof *plan);
    plan->requires = fcListNew(c);
    plan->packages = fcListNew(c);
    fcListAdd(c, x->stack, lib);
    for (i = 0; i < lib->project->references->count; i++) {
        const PjReference* r = (const PjReference*)lib->project->references->items[i];
        PjLoaded* sub;
        PjLibrary* subPlan;
        if (!pjRefIsProject(r)) { fcListAdd(c, plan->packages, (void*)r); continue; }
        if ((sub = pjReferenced(x, lib, r)) != NULL && (subPlan = pjPlanOf(x, sub)) != NULL) fcListAdd(c, plan->requires, (void*)subPlan->importName);
    }
    fcListRemoveAt(x->stack, x->stack->count - 1);
    plan->sources = fcListNew(c);
    {
        /* the library and the libraries it needs (the ones its references planned just before) */
        FcList* context = fcListCopy(c, lib->files);
        FcList* needed = fcListNew(c);
        int q;
        for (i = 0; i < plan->requires->count; i++) fcListAdd(c, needed, plan->requires->items[i]);
        for (q = 0; q < needed->count; q++) {
            int m;
            for (m = 0; m < x->libraries->count; m++) {
                PjLibrary* other = (PjLibrary*)x->libraries->items[m];
                int f, r;
                if (!pjIEq(other->importName, (const char*)needed->items[q])) continue;
                for (f = 0; f < other->project->files->count; f++) fcListAdd(c, context, other->project->files->items[f]);
                for (r = 0; r < other->requires->count; r++) fcListAdd(c, needed, other->requires->items[r]);
            }
        }
        pjReadSources(c, x->errors, lib->files, lib->project->name, fcFmt(c, "%s: ", lib->project->name), plan->sources, context, pjMergeSettings(c, lib, x->w), pjPackageSpecs(c, plan->packages, NULL));
    }
    plan->importName = pjImportName(c, lib->project);
    plan->project = lib;
    plan->settings = pjMergeSettings(c, lib, x->w);
    plan->native = pjNativesResolve(c, lib, x->errors);
    fcDictPut(x->byProjectPath, lib->project->filePath, plan);
    for (i = 0; i < x->libraries->count; i++) if (pjIEq(((PjLibrary*)x->libraries->items[i])->importName, plan->importName)) clash = (PjLibrary*)x->libraries->items[i];
    if (clash && clash->project != lib)
        fcListAdd(c, x->errors, (void*)fcFmt(c, "The libraries '%s' and '%s' have the same import name '%s': set 'import' in one of them.", clash->project->project->name, lib->project->name, plan->importName));
    else if (clash) { for (i = 0; i < x->libraries->count; i++) if (x->libraries->items[i] == clash) x->libraries->items[i] = plan; }
    else fcListAdd(c, x->libraries, plan);
    return plan;
}
static PjPlan* pjPlanCreate(PjWorkspace* w, PjLoaded* project, bool tests) {
    FcCtx* c = w->c;
    PjPlanning x;
    PjPlan* plan = (PjPlan*)fcAlloc(c, sizeof *plan);
    FcList* files = fcListNew(c);
    int i;
    x.w = w; x.errors = fcListNew(c); x.libraries = fcListNew(c); x.byProjectPath = fcDictNew(c, FC_KEY_STR); x.stack = fcListNew(c);
    fcListAdd(c, x.stack, project);
    pjRefresh(c, project);
    for (i = 0; i < project->problems->count; i++) fcListAdd(c, x.errors, project->problems->items[i]);
    plan->packages = fcListNew(c);
    for (i = 0; i < project->project->references->count; i++) {
        const PjReference* r = (const PjReference*)project->project->references->items[i];
        PjLoaded* lib;
        if (!pjRefIsProject(r)) { fcListAdd(c, plan->packages, (void*)r); continue; }
        if ((lib = pjReferenced(&x, project, r)) != NULL) pjPlanOf(&x, lib);
    }
    plan->sources = fcListNew(c);
    for (i = 0; i < project->files->count; i++) fcListAdd(c, files, project->files->items[i]);
    if (tests) for (i = 0; i < project->testFiles->count; i++) fcListAdd(c, files, project->testFiles->items[i]);
    {
        FcList* context = fcListCopy(c, files);
        int q, f;
        for (q = 0; q < x.libraries->count; q++) {
            const PjLibrary* other = (const PjLibrary*)x.libraries->items[q];
            for (f = 0; f < other->project->files->count; f++) fcListAdd(c, context, other->project->files->items[f]);
        }
        pjReadSources(c, x.errors, files, project->project->name, "", plan->sources, context, pjMergeSettings(c, project, w), pjPackageSpecs(c, plan->packages, x.libraries));
    }
    if (plan->sources->count == 0 && project->project->type == PJ_EXE && x.errors->count == 0) fcListAdd(c, x.errors, (void*)fcFmt(c, "The project '%s' has no files.", project->project->name));
    plan->project = project;
    plan->libraries = x.libraries;
    plan->settings = pjMergeSettings(c, project, w);
    plan->errors = x.errors;
    plan->native = pjNativesResolve(c, project, x.errors);
    return plan;
}

/* ---- ProjectBuilder (the parts without the linker) ---- */
static PjLoaded* pjSelectProject(PjWorkspace* w, const char* name) {
    FcCtx* c = w->c;
    PjLoaded* p;
    int i;
    if (name) {
        FcList* names = fcListNew(c);
        if ((p = pjFindByName(w, name)) != NULL) return p;
        for (i = 0; i < w->all->count; i++) if (pjIEq(((PjLoaded*)w->all->items[i])->project->name, name)) return (PjLoaded*)w->all->items[i];
        for (i = 0; i < w->members->count; i++) fcListAdd(c, names, (void*)((PjLoaded*)w->members->items[i])->project->name);
        pjThrow(c, fcFmt(c, "There is no project '%s' (projects: %s).", name, fgJoin(c, names, ", ")));
    }
    if (!(p = pjStartup(w))) pjThrow(c, "The workspace has no project.");
    return p;
}
static PjPlan* pjPlanOrThrow(PjWorkspace* w, PjLoaded* project) {
    PjPlan* plan = pjPlanCreate(w, project, false);
    if (plan->errors->count > 0) pjThrow(w->c, fgJoin(w->c, plan->errors, "\n"));
    return plan;
}
static bool pjAllDigits(const char* s) { if (!*s) return false; for (; *s; s++) if (!isdigit((unsigned char)*s)) return false; return true; }
static const char* pjPackageVersion(FcCtx* c, const char* version) {
    FcList* parts;
    if (!version) return "1.0.0";
    parts = fgSplit(c, version, '.');
    if (parts->count >= 3 && pjAllDigits((const char*)parts->items[0]) && pjAllDigits((const char*)parts->items[1]) && pjAllDigits((const char*)parts->items[2]))
        return fcFmt(c, "%s.%s.%s", (const char*)parts->items[0], (const char*)parts->items[1], (const char*)parts->items[2]);
    if (parts->count == 2 && pjAllDigits((const char*)parts->items[0]) && pjAllDigits((const char*)parts->items[1])) return fcFmt(c, "%s.0", version);
    if (parts->count == 1 && pjAllDigits((const char*)parts->items[0])) return fcFmt(c, "%s.0.0", version);
    return "1.0.0";
}
/* ---- versionAutoIncrement: the number after a publish or a pack (docs/tools/projects.md "The version") ----
 * "build" raises the fourth number of `version` (major.minor.patch.build: 1.2.3 -> 1.2.3.1 -> 1.2.3.2 - the version of the package stays 1.2.3, the
 * version info of a program for Windows shows all four), "patch" the third (1.2.3 -> 1.2.4, a build number goes back to 0: 1.2.3.5 -> 1.2.4.0 - the
 * package gets a new version). The number lives in the project file: forge writes the new one into `settings.version` in place (the rest of the file
 * stays as it is) once the build has succeeded - a release is reproducible from the committed project, and a failed build takes no number. */
static const char* pjNextVersion(FcCtx* c, const char* version, const char* kind) {
    FcList* parts = fgSplit(c, version, '.');
    long n[4] = { 0, 0, 0, 0 };
    int count = parts->count, i;
    if (count < 1 || count > 4) return NULL;
    for (i = 0; i < count; i++) {
        const char* p = (const char*)parts->items[i];
        if (!pjAllDigits(p) || strlen(p) > 9) return NULL;
        n[i] = strtol(p, NULL, 10);
    }
    if (fcAsciiIEq(kind, "patch")) {
        n[2]++;
        if (count == 4) n[3] = 0;
        return count == 4 ? fcFmt(c, "%ld.%ld.%ld.%ld", n[0], n[1], n[2], n[3]) : fcFmt(c, "%ld.%ld.%ld", n[0], n[1], n[2]);
    }
    n[3] = count == 4 ? n[3] + 1 : 1;
    return fcFmt(c, "%ld.%ld.%ld.%ld", n[0], n[1], n[2], n[3]);
}
/* the new version for this build when the project asks for one (else NULL): set into the plan's settings, so that the package and the program carry
 * it; the project must write its own `settings.version` (forge writes the number back there) */
static const char* pjAutoVersion(FcCtx* c, PjPlan* plan) {
    const PjSettings* own = plan->project->project->settings;
    const char* next;
    if (!plan->settings->versionAutoIncrement) return NULL;
    if (!own || !own->version)
        pjThrow(c, fcFmt(c, "%s: settings.versionAutoIncrement needs the project's own settings.version (\"version\": \"1.0.0\") - forge raises it there.", plan->project->project->name));
    if (!(next = pjNextVersion(c, own->version, plan->settings->versionAutoIncrement)))
        pjThrow(c, fcFmt(c, "%s: settings.version '%s' is not one to raise - versionAutoIncrement needs numbers: major.minor.patch or major.minor.patch.build.", plan->project->project->name, own->version));
    plan->settings->version = next;
    return next;
}
/* `settings.version` of the project file replaced by `version`, in place (comments, order, spaces and line ends stay); false: not written */
static bool pjWriteProjectVersion(FcCtx* c, const char* path, const char* version) {
    const char* text = pjReadAllText(c, path);
    FjError error;
    FjValue* root;
    FjValue* v;
    const unsigned char* bytes;
    size_t n = 0, end, rawN = 0;
    uint8_t* raw;
    bool bom;
    FcBuf b = {0};
    bool ok;
    if (!text || !(root = fjParse(c, text, &error, NULL)) || !(v = fjProp(fjProp(root, "settings"), "version")) || v->kind != FJK_STRING) return false;
    raw = fbReadFile(path, &rawN);
    bom = raw && rawN >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF;
    free(raw);
    bytes = fjBytes(c, text, &n);
    if (v->start >= n || bytes[v->start] != '"') return false;
    for (end = v->start + 1; end < n && bytes[end] != '"'; end++) if (bytes[end] == '\\') end++;
    if (end >= n) return false;
    if (bom && !(n >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)) fcBufStr(&b, "\xEF\xBB\xBF");
    else fcBufStr(&b, "");
    fcBufPut(&b, (const char*)bytes, v->start);
    fcBufFmt(&b, "\"%s\"", version);
    fcBufPut(&b, (const char*)bytes + end + 1, n - end - 1);
    ok = nbWriteBytes(c, path, b.p, b.len);
    fcBufFree(&b);
    return ok;
}
static const char* pjPackagePathFor(FcCtx* c, const PjPlan* plan, const char* outputDirectory) {
    const char* dir = pjFull(c, outputDirectory ? outputDirectory : plan->settings->output ? plan->settings->output : nbCombine(c, plan->project->project->directory, "out"), ".");
    return nbCombine(c, dir, fcFmt(c, "%s-%s.fpk", plan->project->project->name, pjPackageVersion(c, plan->settings->version)));
}

/* pjMapResourcePaths: the path of every `new Resource("path")` in the code of the line by what `map` makes of it */
typedef const char* (*PjMapResource)(void* state, const char* written);
static const char* pjMapResourcePaths(FcCtx* c, const char* line, PjMapResource map, void* state) {
    FcU16 u = {0}, out = {0};
    const uint16_t* p;
    int n, i = 0, copied = 0;
    const char* r;
    static const uint16_t kResource[] = { 'R', 'e', 's', 'o', 'u', 'r', 'c', 'e' };
    if (!strstr(line, "Resource")) return line;
    fcU16FromFc8(line, &u);
    p = u.p; n = u.len;
    while (i + 3 <= n) {
        int j, strStart, strEnd;
        if (!(p[i] == 'n' && p[i + 1] == 'e' && p[i + 2] == 'w' && (i == 0 || !fcIsWordUnit(p[i - 1])))) { i++; continue; }
        j = i + 3;
        if (j >= n || !fcIsRegexSpace(p[j])) { i++; continue; }
        while (j < n && fcIsRegexSpace(p[j])) j++;
        if (j + 8 > n || memcmp(p + j, kResource, sizeof kResource) != 0) { i++; continue; }
        j += 8;
        while (j < n && fcIsRegexSpace(p[j])) j++;
        if (j >= n || p[j] != '(') { i++; continue; }
        j++;
        while (j < n && fcIsRegexSpace(p[j])) j++;
        if (j >= n || p[j] != '"') { i++; continue; }
        strStart = ++j;
        while (j < n && p[j] != '"') { if (p[j] == '\\') { if (j + 1 >= n) break; j += 2; } else j++; }
        if (j >= n || p[j] != '"') { i++; continue; }
        strEnd = j++;
        while (j < n && fcIsRegexSpace(p[j])) j++;
        if (j >= n || p[j] != ')') { i++; continue; }
        j++;
        if (fcIsCodeAt(p, n, i)) {
            FcU16 path = {0};
            const char* mapped;
            const unsigned char* q;
            int k;
            for (k = strStart; k < strEnd; k++) {
                uint16_t ch = p[k];
                if (ch == '\\' && k + 1 < strEnd) { uint16_t e = p[++k]; fcU16Unit(&path, e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e); }
                else fcU16Unit(&path, ch);
            }
            mapped = map(state, fc8FromU16(c, path.p, path.len));
            fcU16Free(&path);
            fcU16Put(&out, p + copied, i - copied);
            for (q = (const unsigned char*)"new Resource(\""; *q; q++) fcU16Unit(&out, *q);
            for (q = (const unsigned char*)mapped; *q;) {
                uint16_t ch = fc8Next(&q);
                if (ch == '\\' || ch == '"') fcU16Unit(&out, '\\');
                fcU16Unit(&out, ch);
            }
            fcU16Unit(&out, '"'); fcU16Unit(&out, ')');
            copied = j;
        }
        i = j;
    }
    fcU16Put(&out, p + copied, n - copied);
    r = fc8FromU16(c, out.p, out.len);
    fcU16Free(&u);
    fcU16Free(&out);
    return r;
}
/* pjFlatten */
typedef struct PjFlat { FcCtx* c; FcBuf sb; FcDict* done; FcList* imports; FcList* resourceKeys; FcList* resourceValues; const char* baseDirectory; const char* file; } PjFlat;
static bool pjLineDirective(const char* line, const char* word, const char** arg, size_t* argLen) {   /* ^[ \t]*#word[ \t]+"([^"\r\n]+)" */
    const char* p = line;
    const char* s;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '#' || !fcStartsWith(p + 1, word)) return false;
    p += 1 + strlen(word);
    if (*p != ' ' && *p != '\t') return false;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '"') return false;
    s = ++p;
    while (*p && *p != '"' && *p != '\r' && *p != '\n') p++;
    if (*p != '"' || p == s) return false;
    *arg = s;
    *argLen = (size_t)(p - s);
    return true;
}
static const char* pjResourceKey(void* state, const char* written) {
    PjFlat* f = (PjFlat*)state;
    FcCtx* c = f->c;
    const char* full = pjFull(c, written, fcDirectoryName(c, pjFull(c, f->file, ".")));
    const char* root;
    const char* rel;
    const char* key;
    int k, i;
    if (!nbFileExists(full)) pjThrow(c, fcFmt(c, "%s: the resource '%s' ('%s') does not exist.", pjFileName(f->file), written, full));
    root = pjFull(c, f->baseDirectory ? f->baseDirectory : fcDirectoryName(c, pjFull(c, f->file, ".")), ".");
    rel = pjRelative(c, root, full);
    if (fcStartsWith(rel, "../") || rel[0] == '/') rel = fcFmt(c, "external/%s", pjFileName(full));
    key = rel;
    for (k = 2;; k++) {
        int at = -1;
        for (i = 0; i < f->resourceKeys->count; i++) if (streq0((const char*)f->resourceKeys->items[i], key)) at = i;
        if (at < 0 || streq0((const char*)f->resourceValues->items[at], full)) break;
        { const char* slash = strrchr(rel, '/'); key = fcFmt(c, "%s%d_%s", slash ? fcStrN(c, rel, (size_t)(slash - rel + 1)) : "", k, pjFileName(full)); }
    }
    for (i = 0; i < f->resourceKeys->count; i++) if (streq0((const char*)f->resourceKeys->items[i], key)) { f->resourceValues->items[i] = (void*)full; return key; }
    fcListAdd(c, f->resourceKeys, (void*)key);
    fcListAdd(c, f->resourceValues, (void*)full);
    return key;
}
static void pjFlatAdd(PjFlat* f, const char* path, const char* text, FcList* chain) {
    FcCtx* c = f->c;
    FcList* lines;
    int i, k;
    if (!fcSetAdd(f->done, pjFull(c, path, "."))) return;
    fcBufStr(&f->sb, "// ---- ");
    fcBufStr(&f->sb, pjFileName(path));
    fcBufChar(&f->sb, '\n');
    lines = fgSplit(c, fgReplace(c, text, "\r\n", "\n"), '\n');
    for (i = 0; i < lines->count; i++) {
        const char* line = (const char*)lines->items[i];
        const char* arg;
        size_t argLen;
        if (f->imports && pjLineDirective(line, "import", &arg, &argLen)) {
            const char* name = fcStrN(c, arg, argLen);
            if (!pjListHasIgnoreCase(f->imports, name)) fcListAdd(c, f->imports, (void*)name);
            fcBufStr(&f->sb, "// ");
            fcBufStr(&f->sb, pjTrim(c, line));
            fcBufChar(&f->sb, '\n');
            continue;
        }
        if (!pjLineDirective(line, "include", &arg, &argLen)) {
            if (f->resourceKeys) { const char* saved = f->file; f->file = path; line = pjMapResourcePaths(c, line, pjResourceKey, f); f->file = saved; }
            fcBufStr(&f->sb, line);
            fcBufChar(&f->sb, '\n');
            continue;
        }
        {
            const char* written = fcStrN(c, arg, argLen);
            const char* target = pjFull(c, written, fcDirectoryName(c, pjFull(c, path, ".")));
            FcU16 t = {0};
            const char* included;
            FcList* next;
            for (k = 0; k < chain->count; k++) if (streq0((const char*)chain->items[k], target)) pjThrow(c, fcFmt(c, "Circular include of '%s'.", target));
            if (!nbFileExists(target) || !fcReadText(target, &t)) pjThrow(c, fcFmt(c, "%s: '%s' could not be read: the file '%s' does not exist or cannot be opened.", pjFileName(path), written, target));
            FC_TRY(c) {
                included = pjIsMarkupFile(target) ? fmGenerateScript(c, target, t.p, t.len) : fc8FromU16(c, t.p, t.len);
            } FC_CATCH(c) {
                fcU16Free(&t);
                if (c->err.kind == FC_ERR_MARKUP) pjThrow(c, fcFmt(c, "%s: %s", pjFileName(target), c->err.message));
                fcRethrow(c);
            } FC_END_TRY;
            fcU16Free(&t);
            next = fcListCopy(c, chain);
            fcListAdd(c, next, (void*)target);
            pjFlatAdd(f, target, included, next);
        }
    }
}
static const char* pjFlatten(FcCtx* c, const FcList* files, FcList* imports, FcList* resourceKeys, FcList* resourceValues, const char* baseDirectory, const PjSettings* settings) {
    PjFlat f;
    int i;
    fmBindingDefault = pjMarkupBindingOf(settings);   /* (a `#include` of a markup file in a source is generated here again: with the binding mode of the project) */
    memset(&f, 0, sizeof f);
    f.c = c; f.done = fcDictNew(c, FC_KEY_STR); f.imports = imports; f.resourceKeys = resourceKeys; f.resourceValues = resourceValues; f.baseDirectory = baseDirectory;
    fcBufStr(&f.sb, "");
    if (settings && settings->noWarn) {   /* (a package has no settings: its sources carry the project's `noWarn`) */
        bool any = false;
        for (i = 0; i < settings->noWarn->count; i++) if (fcIsWarningCode(fcWarningCodeOf(c, (const char*)settings->noWarn->items[i]))) {
            fcBufFmt(&f.sb, "%s%s", any ? ", " : "#nowarn ", fcWarningCodeOf(c, (const char*)settings->noWarn->items[i]));
            any = true;
        }
        if (any) fcBufChar(&f.sb, '\n');
    }
    for (i = 0; i < files->count; i++) {
        const PjSource* s = (const PjSource*)files->items[i];
        FcList* chain = fcListNew(c);
        fcListAdd(c, chain, (void*)pjFull(c, s->path, "."));
        pjFlatAdd(&f, s->path, s->text, chain);
    }
    fmBindingDefault = 0;
    return fcBufDone(c, &f.sb);
}

/* ---- ProjectContent and PublishSettings ---- */
static int pjCmpCopyItem(const void* a, const void* b) { return strcmp((*(const PjCopyItem* const*)a)->relativePath, (*(const PjCopyItem* const*)b)->relativePath); }
static FcList* pjContentItemsOf(FcCtx* c, const PjPlan* plan) {
    FcDict* items = fcDictNew(c, FC_KEY_STR);
    FcList* r = fcListNew(c);
    int i, k;
    for (i = 0; i < plan->libraries->count; i++) {
        PjLoaded* lib = ((PjLibrary*)plan->libraries->items[i])->project;
        for (k = 0; k < lib->copyFiles->count; k++) fcDictPut(items, ((PjCopyItem*)lib->copyFiles->items[k])->relativePath, lib->copyFiles->items[k]);
    }
    for (k = 0; k < plan->project->copyFiles->count; k++) fcDictPut(items, ((PjCopyItem*)plan->project->copyFiles->items[k])->relativePath, plan->project->copyFiles->items[k]);
    FC_DICT_EACH(items, e) fcListAdd(c, r, e->value);
    pjStableSort(r, pjCmpCopyItem);
    return r;
}
static bool pjFileTime(const char* path, struct stat* st) { return stat(path, st) == 0 && S_ISREG(st->st_mode); }
static int64_t pjMtimeTicks(const struct stat* st) {   /* LastWriteTimeUtc in ticks (100 ns) since 0001-01-01 */
#if defined(__APPLE__)
    return (int64_t)st->st_mtimespec.tv_sec * 10000000 + st->st_mtimespec.tv_nsec / 100 + 621355968000000000LL;
#elif defined(_WIN32)
    return (int64_t)st->st_mtime * 10000000 + 621355968000000000LL;
#else
    return (int64_t)st->st_mtim.tv_sec * 10000000 + st->st_mtim.tv_nsec / 100 + 621355968000000000LL;
#endif
}
static bool pjIsSameCopy(const char* source, const char* destination) {
    struct stat a, b;
    if (!pjFileTime(destination, &b) || !pjFileTime(source, &a)) return false;
    return b.st_size == a.st_size && pjMtimeTicks(&b) >= pjMtimeTicks(&a);
}
/* CopyFile: next to the place first, then moved there; the time and the mode of the original */
static bool pjCopyFile(FcCtx* c, const char* source, const char* destination, const char** problem) {
    const char* temp = fcFmt(c, "%s.%.8s.tmp", destination, nbGuid(c));
    struct stat st;
#ifndef _WIN32
    struct timespec times[2];
#endif
    nbMkdirs(c, fcDirectoryName(c, destination));
    if (!nbCopyFile(c, source, temp)) { *problem = fcFmt(c, "Could not copy '%s'.", source); unlink(temp); return false; }
    if (stat(source, &st) == 0) {
#if defined(_WIN32)
        struct _utimbuf t;   /* (the seconds: what the C runtime of Windows has) */
        t.actime = st.st_atime; t.modtime = st.st_mtime;
        fwUtime(temp, &t);
#else
#if defined(__APPLE__)
        times[1] = st.st_mtimespec;
#else
        times[1] = st.st_mtim;
#endif
        times[1].tv_nsec = times[1].tv_nsec / 100 * 100;   /* (in steps of 100 ns, as Windows has it; only the time of the last write) */
        times[0].tv_sec = 0;
        times[0].tv_nsec = UTIME_OMIT;
        utimensat(AT_FDCWD, temp, times, 0);
        chmod(temp, st.st_mode & 07777);
#endif
    }
    if (rename(temp, destination) != 0) { *problem = fcFmt(c, "Could not move '%s'.", temp); unlink(temp); return false; }
    return true;
}
typedef struct PjCopyResult { FcList* copied; int upToDate; FcList* problems; } PjCopyResult;
static PjCopyResult pjContentCopyTo(FcCtx* c, const FcList* items, const char* folder) {
    PjCopyResult r;
    int i;
    r.copied = fcListNew(c); r.problems = fcListNew(c); r.upToDate = 0;
    for (i = 0; i < items->count; i++) {
        const PjCopyItem* item = (const PjCopyItem*)items->items[i];
        const char* destination = pjFull(c, item->relativePath, folder);
        const char* problem = NULL;
        if (!item->always && pjIsSameCopy(item->source, destination)) { r.upToDate++; continue; }
        if (pjCopyFile(c, item->source, destination, &problem)) fcListAdd(c, r.copied, (void*)destination);
        else fcListAdd(c, r.problems, (void*)fcFmt(c, "%s: %s", item->relativePath, problem));
    }
    return r;
}
/* pub/<tag>/ of the solution (without one of the project): one folder for all its programs; the packages of its libraries in pub/packages/ */
static const char* pjDefaultPublishTarget(FcCtx* c, const PjLoaded* project, const char* solutionDirectory, const char* tag) {
    const char* root = solutionDirectory ? solutionDirectory : project->project->directory;
    const char* pub = nbCombine(c, root, "pub");
    if (solutionDirectory && pjPublishRank(project->project) == 2) return pjFull(c, pub, ".");   /* (the installer: beside the folder it packs) */
    return pjFull(c, nbCombine(c, pub, project->project->type == PJ_LIBRARY ? "packages" : tag), ".");
}
/* Environment.ExpandEnvironmentVariables: %NAME% of a variable that is set */
static const char* pjExpandEnv(FcCtx* c, const char* s) {
    FcBuf b = {0};
    const char* p = s;
    fcBufStr(&b, "");
    while (*p) {
        const char* end;
        if (*p == '%' && (end = strchr(p + 1, '%')) != NULL) {
            const char* name = fcStrN(c, p + 1, (size_t)(end - p - 1));
            const char* value = *name ? getenv(name) : NULL;
            if (value) { fcBufStr(&b, value); p = end + 1; continue; }
            fcBufStr(&b, fcStrN(c, p, (size_t)(end - p)));
            p = end;
            continue;
        }
        fcBufChar(&b, *p++);
    }
    return fcBufDone(c, &b);
}
static FcList* pjPublishTargetFolders(FcCtx* c, const PjLoaded* project, const char* solutionDirectory, const char* tag) {
    const char* root = solutionDirectory ? solutionDirectory : project->project->directory;
    const PjPublish* publish = project->project->publish;
    FcList* r = fcListNew(c);
    int i;
    if (publish && publish->targets)
        for (i = 0; i < publish->targets->count; i++) {
            const char* t = (const char*)publish->targets->items[i];
            const char* full;
            if (pjIsWhite(t)) continue;
            full = pjFull(c, pjExpandEnv(c, pjTrim(c, t)), root);
            if (!fcListHasStr(r, full)) fcListAdd(c, r, (void*)full);
        }
    if (r->count == 0) fcListAdd(c, r, (void*)pjDefaultPublishTarget(c, project, solutionDirectory, tag));
    return r;
}
