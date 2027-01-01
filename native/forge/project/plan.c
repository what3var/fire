/* native/forge/project/plan.c - `forge plan --json <project|solution> [--relative]` (docs/spec/PLAN_JSON.md, docs/ROADMAP_IDE.md I5/E11): the model of a project
 * or solution as forge computes it - the projects, their references, files, build actions, settings, libraries with their import names, the build order,
 * the natives, the generators and the start project - so that a client (spark) needs no project model of its own. It is the same computation as `build`
 * (workspace.c: pjWorkspaceOpen, pjPlanCreate) and as `projectplan` (cli.c, the model as text); only the sources are not generated (a plan
 * reads which files there are, it does not run generators: pjPlanNoGenerate). Paths are absolute, with `--relative` relative to the folder of the file. */

typedef struct PnOut { FcCtx* c; PkW w; const char* root; } PnOut;
static const char* pnPath(PnOut* o, const char* path) {
    if (!path) return NULL;
    path = pjFull(o->c, path, ".");
    return o->root ? pjRelative(o->c, o->root, path) : path;
}
static void pnStr(PnOut* o, const char* name, const char* value) { pkWName(&o->w, name); if (value) pkWStr(&o->w, value); else pkWRaw(&o->w, "null"); }
static void pnPathProp(PnOut* o, const char* name, const char* path) { pnStr(o, name, pnPath(o, path)); }
static void pnBool(PnOut* o, const char* name, bool v) { pkWName(&o->w, name); pkWBool(&o->w, v); }
static void pnPaths(PnOut* o, const char* name, const FcList* paths) {
    int i;
    pkWName(&o->w, name);
    pkWStart(&o->w, '[');
    for (i = 0; paths && i < paths->count; i++) pkWStr(&o->w, pnPath(o, (const char*)paths->items[i]));
    pkWEnd(&o->w, ']');
}
static void pnStrs(PnOut* o, const char* name, const FcList* l) { pkWName(&o->w, name); pkWStrList(&o->w, l); }

/* the settings as they are set (merged: the project's over the solution's) */
static void pnSettings(PnOut* o, const char* name, const PjSettings* s) {
    PkW* w = &o->w;
    pkWName(w, name);
    if (!s) { pkWRaw(w, "null"); return; }
    pkWStart(w, '{');
#define PN_S(key, v) if (v) pnStr(o, key, v)
#define PN_I(key, v) if ((v) != FC_NULL_INT) { pkWName(w, key); pkWInt(w, v); }
    PN_S("subsystem", s->subsystem); PN_S("mode", s->mode); PN_I("floatWidth", s->floatWidth); PN_I("intWidth", s->intWidth);
    PN_S("arrayWidth", s->arrayWidth == FC_ARRAY_NATIVE ? "native" : 0);
    if (s->arrayWidth > 0) { PN_I("arrayWidth", s->arrayWidth); }
    PN_S("name", s->name); PN_S("codename", s->codename); PN_S("description", s->description); PN_S("author", s->author); PN_S("license", s->license);
    PN_S("comments", s->comments);
    if (s->icon) pnPathProp(o, "icon", s->icon);
    PN_S("version", s->version); PN_S("fileVersion", s->fileVersion);
    if (s->defines) pnStrs(o, "defines", s->defines);
    if (s->noWarn) pnStrs(o, "noWarn", s->noWarn);
    PN_S("engine", s->engine); PN_S("target", s->target); PN_S("toolchain", s->toolchain); PN_S("linkage", s->linkage); PN_S("windowClass", s->windowClass); PN_S("markupBinding", s->markupBinding); PN_S("versionAutoIncrement", s->versionAutoIncrement); PN_S("defaultNamespace", s->defaultNamespace); PN_S("stripping", s->stripping);
    PN_S("optimize", s->optimize);
    if (s->output) pnPathProp(o, "output", s->output);
    PN_S("typeChecking", s->typeChecking); PN_S("globalJobs", s->globalJobs); PN_S("stackTrace", s->stackTrace); PN_S("stackGuard", s->stackGuard); PN_S("memoryReserve", s->memoryReserve);
    if (s->arguments) pnStrs(o, "arguments", s->arguments);
    PN_S("port", s->port); PN_I("baud", s->baud);
#undef PN_S
#undef PN_I
    pkWEnd(w, '}');
}
static void pnNative(PnOut* o, const char* name, const PjNativePart* part) {
    PkW* w = &o->w;
    const PkNative* n;
    int i;
    pkWName(w, name);
    if (!part) { pkWRaw(w, "null"); return; }
    n = part->native;
    pkWStart(w, '{');
    pnStr(o, "import", part->importName);
    pnStr(o, "project", part->projectName);
    pnPathProp(o, "projectFile", part->projectFile);
    pnStr(o, "language", n->m.language ? n->m.language : "c++");
    pnPaths(o, "sources", n->m.sources->files);
    pkWName(w, "platformSources");
    pkWStart(w, '{');
    for (i = 0; i < n->m.platformSources->count; i++) { const FgKeyed* k = (const FgKeyed*)n->m.platformSources->items[i]; pnPaths(o, k->key, ((const FgSrcList*)k->value)->files); }
    pkWEnd(w, '}');
    pnStrs(o, "platforms", n->m.platforms);
    pnPaths(o, "headers", n->m.headers);
    pnPaths(o, "units", n->m.units);
    pkWName(w, "functions");
    pkWStart(w, '[');
    for (i = 0; i < n->m.functions->count; i++) {
        const FgPkgFn* fn = (const FgPkgFn*)n->m.functions->items[i];
        pkWStart(w, '{');
        pnStr(o, "name", fn->name);
        pkWName(w, "arguments"); pkWInt(w, fn->arguments);
        pnStr(o, n->m.isC ? "c" : "cpp", fgPkgFnSymbol(fn));
        if (fn->returns) pnStr(o, "returns", fn->returns);
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
    pkWName(w, "linkLibraries");
    pkWStart(w, '{');
    for (i = 0; i < n->m.linkLibraries->count; i++) { const FgKeyed* k = (const FgKeyed*)n->m.linkLibraries->items[i]; pnStrs(o, k->key, (const FcList*)k->value); }
    pkWEnd(w, '}');
    pkWEnd(w, '}');
}
static const char* gxGeneratorOf(FcCtx* c, const char* path);   /* (tools/generate.c: which generator makes the source of a file; NULL: none) */
static void pnSources(PnOut* o, const char* name, const FcList* sources) {
    PkW* w = &o->w;
    int i;
    pkWName(w, name);
    pkWStart(w, '[');
    for (i = 0; i < sources->count; i++) {
        const PjSource* s = (const PjSource*)sources->items[i];
        const char* g = gxGeneratorOf(o->c, s->path);
        pkWStart(w, '{');
        pnPathProp(o, "path", s->path);
        pnStr(o, "generator", g);
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
}
/* files with their build action (the paths relative to the project or solution, with '/'; `entry`, `always` and `includedBy` only where they are) */
static void pnItems(PnOut* o, const FcList* items) {
    PkW* w = &o->w;
    int i;
    pkWName(w, "items");
    pkWStart(w, '[');
    for (i = 0; i < items->count; i++) {
        const PjItem* it = (const PjItem*)items->items[i];
        pkWStart(w, '{');
        pnStr(o, "path", it->path);
        pnStr(o, "action", pjActionNames[it->action]);
        pnStr(o, "by", pjByNames[it->by]);
        if (it->entry) pnStr(o, "entry", it->entry);
        if (it->always) pnBool(o, "always", true);
        if (it->includedBy) pnStr(o, "includedBy", it->includedBy);
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
}
/* the folders with their state and build action (`decided`: only those an entry or automation/ decides) */
static void pnFolders(PnOut* o, const PjFolderMap* map, bool decided) {
    PkW* w = &o->w;
    int i;
    pkWStart(w, '[');
    for (i = 0; map && i < map->order->count; i++) {
        const PjFolderInfo* f = (const PjFolderInfo*)fcDictGet(map->folders, map->order->items[i]);
        if (!f || (decided && (f->by == PJ_BY_DEFAULT || f->action == PJ_ACT_NATIVE || f->reason == PJ_FR_BUILDOUTPUT || f->reason == PJ_FR_GITIGNORE))) continue;
        pkWStart(w, '{');
        pnStr(o, "path", f->path);
        pnStr(o, "state", pjFolderStates[f->state]);
        pnStr(o, "reason", pjFolderReasons[f->reason]);
        pnStr(o, "entry", f->entry);
        pnStr(o, "action", pjActionNames[f->action]);
        pnStr(o, "by", pjByNames[f->by]);
        if (f->actionEntry && f->actionEntry != f->entry) pnStr(o, "actionEntry", f->actionEntry);
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
}
static void pnActions(PnOut* o, const FcList* keys, const FcList* values) {
    int i;
    pkWName(&o->w, "buildActions");
    pkWStart(&o->w, '{');
    for (i = 0; keys && i < keys->count; i++) pnStr(o, (const char*)keys->items[i], (const char*)values->items[i]);
    pkWEnd(&o->w, '}');
}
static void pnReferences(PnOut* o, PjWorkspace* ws, const PjLoaded* p) {
    PkW* w = &o->w;
    FcCtx* c = o->c;
    int i;
    pkWName(w, "references");
    pkWStart(w, '[');
    for (i = 0; i < p->project->references->count; i++) {
        const PjReference* r = (const PjReference*)p->project->references->items[i];
        pkWStart(w, '{');
        if (pjRefIsProject(r)) {
            const char* full = pjFull(c, pjReplaceChar(c, r->project, '\\', '/'), p->project->directory);
            PjLoaded* target = (PjLoaded*)fcDictGet(ws->byPath, full);
            pnStr(o, "project", r->project);
            pnPathProp(o, "path", full);
            pnStr(o, "name", target ? target->project->name : NULL);
            pnStr(o, "import", target ? pjImportName(c, target->project) : NULL);
            pnBool(o, "exists", nbFileExists(full));
        } else {
            pnStr(o, "package", r->package);
            pnStr(o, "version", r->version);
        }
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
}
static void pnGenerators(PnOut* o, const char* name, const FjValue* v) { pkWName(&o->w, name); if (v) pkWValue(&o->w, v); else pkWRaw(&o->w, "null"); }

/* the scripts (null: no file has the action automation and nothing is said about them): what forge runs, their files with the circuits and boards of the simulation, what they need */
static void pnAutomation(PnOut* o, const PjScripts* s, const PjAutomation* a) {
    PkW* w = &o->w;
    int i;
    pkWName(w, "automation");
    if (!a && s->files->count == 0) { pkWRaw(w, "null"); return; }
    pkWStart(w, '{');
    if (s->build) pnPathProp(o, "build", s->build); else pnStr(o, "build", NULL);
    if (s->publish) pnPathProp(o, "publish", s->publish); else pnStr(o, "publish", NULL);
    pnPaths(o, "files", s->files);
    pkWName(w, "needs");
    pkWStart(w, '[');
    for (i = 0; a && i < a->needs->count; i++) {
        const PjNeed* n = (const PjNeed*)a->needs->items[i];
        pkWStart(w, '{');
        pnStr(o, "kind", n->kind);
        pnStr(o, "name", n->value);
        pnStr(o, "why", n->why);
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
    pnStrs(o, "problems", s->problems);
    pkWEnd(w, '}');
}
static void pnProject(PnOut* o, PjWorkspace* ws, PjLoaded* p) {
    FcCtx* c = o->c;
    PkW* w = &o->w;
    PjPlan* volatile plan = NULL;
    const char* volatile planException = NULL;
    int i;
    pkWStart(w, '{');
    pnStr(o, "name", p->project->name);
    pnPathProp(o, "path", p->project->filePath);
    pnPathProp(o, "directory", p->project->directory);
    pnStr(o, "type", p->project->type == PJ_LIBRARY ? "library" : "exe");
    pnStr(o, "tag", p->project->tag);
    pnStr(o, "import", pjImportName(c, p->project));
    pnStr(o, "namespace", p->project->type == PJ_LIBRARY && !p->project->standard ? pjImportName(c, p->project) : NULL);
    pnStr(o, "defaultNamespace", p->project->standard ? NULL : pjDefaultNamespace(c, p->project->settings, p->project->name));
    pnBool(o, "standard", p->project->standard);
    pnBool(o, "inSolution", p->inSolution);
    pnStr(o, "entry", p->project->entry);
    { PjScripts scripts = pjScriptsOf(c, p->project->directory, p->project->automation, p->items); pnAutomation(o, &scripts, p->project->automation); }
    /* "syncGitignore" of the project file as written: true, false, or null (not written: the .gitignore is synchronised) */
    pkWName(w, "syncGitignore");
    if (p->project->syncGitignore < 0) pkWRaw(w, "null"); else pkWBool(w, p->project->syncGitignore != 0);
    pnStrs(o, "problems", p->problems);
    pnReferences(o, ws, p);
    pnPaths(o, "files", p->files);
    pnPaths(o, "testFiles", p->testFiles);
    pnPaths(o, "contentFiles", p->contentFiles);
    pnPaths(o, "ignoredFiles", p->ignoredFiles);
    pnPaths(o, "win32Resources", p->win32Resources);
    pkWName(w, "copyFiles");
    pkWStart(w, '[');
    for (i = 0; i < p->copyFiles->count; i++) {
        const PjCopyItem* item = (const PjCopyItem*)p->copyFiles->items[i];
        pkWStart(w, '{');
        pnPathProp(o, "path", item->source);
        pnStr(o, "target", item->relativePath);
        pnBool(o, "always", item->always);
        pkWEnd(w, '}');
    }
    pkWEnd(w, ']');
    pnActions(o, p->project->buildActionKeys, p->project->buildActionValues);
    pkWName(w, "folders");
    pnFolders(o, p->folderMap, false);
    pnItems(o, p->items);   /* (every file) */
    pnStrs(o, "notes", p->notes);
    pnSettings(o, "ownSettings", p->project->settings);
    pnGenerators(o, "generators", p->project->generators);
    pnGenerators(o, "spark", p->project->spark);
    pnPathProp(o, "outputFolder", pjOutputFolder(c, p->project->directory, pjBuildTag(c, NULL, NULL, NULL)));
    if (p->project->type == PJ_EXE)
        pnPathProp(o, "program", pjProgramPath(c, p->project->directory, p->project->name, pjBuildTag(c, NULL, NULL, NULL), fgHostTarget()->programExtension));
    FC_TRY(c) {
        plan = pjPlanCreate(ws, p, false);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
        planException = c->err.message;
    } FC_END_TRY;
    pkWName(w, "plan");
    if (!plan) {
        pkWStart(w, '{');
        pkWName(w, "errors");
        pkWStart(w, '[');
        pkWStr(w, planException ? planException : "?");
        pkWEnd(w, ']');
        pkWEnd(w, '}');
    } else {
        FcList* names = fcListNew(c);
        FcList* order;
        FcList* items = pjContentItemsOf(c, plan);
        pkWStart(w, '{');
        pnStrs(o, "errors", plan->errors);
        pnSources(o, "sources", plan->sources);
        pkWName(w, "packages");
        pkWStart(w, '[');
        for (i = 0; i < plan->packages->count; i++) {
            const PjReference* r = (const PjReference*)plan->packages->items[i];
            pkWStart(w, '{');
            pnStr(o, "package", r->package);
            pnStr(o, "version", r->version);
            pkWEnd(w, '}');
        }
        pkWEnd(w, ']');
        pnSettings(o, "settings", plan->settings);
        pnNative(o, "native", plan->native);
        /* the libraries as `forge serve` takes them (its `project` message: names, import, name, namespace, requires, files, projectFile, inSolution) */
        pkWName(w, "libraries");
        pkWStart(w, '[');
        for (i = 0; i < plan->libraries->count; i++) {
            const PjLibrary* l = (const PjLibrary*)plan->libraries->items[i];
            FcList* files = fcListNew(c);
            FcList* packages = fcListNew(c);
            int k;
            for (k = 0; k < l->sources->count; k++) fcListAdd(c, files, (void*)((const PjSource*)l->sources->items[k])->path);
            for (k = 0; k < l->packages->count; k++) fcListAdd(c, packages, (void*)((const PjReference*)l->packages->items[k])->package);
            pkWStart(w, '{');
            pkWName(w, "names"); pkWStart(w, '['); pkWStr(w, l->importName); pkWEnd(w, ']');
            pnStr(o, "import", l->importName);
            pnStr(o, "name", l->project->project->name);
            pnStr(o, "namespace", pjLibraryNamespace(l));
            pnStrs(o, "requires", l->requires);
            pnPaths(o, "files", files);
            pnPathProp(o, "projectFile", l->project->project->filePath);
            pnBool(o, "inSolution", l->project->inSolution);
            pnStrs(o, "packages", packages);
            pnSettings(o, "settings", l->settings);
            pnNative(o, "native", l->native);
            pnGenerators(o, "generators", l->project->project->generators);
            pkWEnd(w, '}');
        }
        pkWEnd(w, ']');
        for (i = 0; i < plan->libraries->count; i++) fcListAdd(c, names, (void*)((PjLibrary*)plan->libraries->items[i])->importName);
        order = pjLibraryOrder(c, plan, names);
        names = fcListNew(c);
        for (i = 0; i < order->count; i++) fcListAdd(c, names, (void*)((PjLibrary*)order->items[i])->importName);
        pnStrs(o, "libraryOrder", names);
        pkWName(w, "contentItems");
        pkWStart(w, '[');
        for (i = 0; i < items->count; i++) {
            const PjCopyItem* item = (const PjCopyItem*)items->items[i];
            pkWStart(w, '{');
            pnPathProp(o, "path", item->source);
            pnStr(o, "target", item->relativePath);
            pnBool(o, "always", item->always);
            pkWEnd(w, '}');
        }
        pkWEnd(w, ']');
        if (p->project->type == PJ_LIBRARY) { pnPathProp(o, "packagePath", pjPackagePathFor(c, plan, NULL)); pnStr(o, "packageVersion", pjPackageVersion(c, plan->settings->version)); }
        pkWEnd(w, '}');
    }
    pkWEnd(w, '}');
}

/* the generators forge knows for this workspace: the built-in ones, those of the installed packages and those of its libraries (tools/generate.c) */
static void gxWriteTable(FcCtx* c, PkW* w, const char* (*path)(void* state, const char* p), void* state);
static const char* pnPathCb(void* state, const char* p) { return pnPath((PnOut*)state, p); }

static int pnPlanMain(int argc, char** argv) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    PnOut o;
    const char* file = NULL;
    bool json = false, relative = false;
    volatile int result = 0;
    int i;
    for (i = 2; i < argc; i++) {
        if (streq0(argv[i], "--json")) json = true;
        else if (streq0(argv[i], "--relative")) relative = true;
        else if (argv[i][0] == '-') { fprintf(stderr, "forge plan: unknown option '%s'\n", argv[i]); return 2; }
        else file = argv[i];
    }
    if (!file || !json) { fprintf(stderr, "usage: forge plan --json <project.fireproj|solution.firesln> [--relative]\n"); return 2; }
    fcCtxInit(c);
    memset(&o, 0, sizeof o);
    o.c = c;
    fcBufStr(&o.w.b, "");
    o.root = relative ? fcDirectoryName(c, pjFull(c, file, ".")) : NULL;
    pjPlanNoGenerate = true;
    FC_TRY(c) {
        PjWorkspace* ws = pjWorkspaceOpen(c, file);
        PjLoaded* startup = pjStartup(ws);
        FcList* order = pjBuildOrder(ws);
        FcList* names = fcListNew(c);
        PkW* w = &o.w;
        pkWStart(w, '{');
        pkWName(w, "format"); pkWInt(w, 1);
        pnStr(&o, "workspace", ws->solution ? ws->solution->name : ws->members->count == 1 ? ((PjLoaded*)ws->members->items[0])->project->name : "");
        pkWName(w, "solution");
        if (ws->solution) {
            pkWStart(w, '{');
            pnStr(&o, "name", ws->solution->name);
            pnPathProp(&o, "path", ws->solution->filePath);
            pnStrs(&o, "projects", ws->solution->projects);
            pnStrs(&o, "folders", ws->solution->folders);
            pnStr(&o, "startup", ws->solution->startup);
            pnSettings(&o, "settings", ws->solution->settings);
            {
                FcList* problems = fcListNew(c);
                PjFolderMap* map = NULL;
                FcList* items = pjSolutionItems(ws, problems, &map);
                pnStrs(&o, "problems", problems);
                pnActions(&o, ws->solution->buildActionKeys, ws->solution->buildActionValues);
                pkWName(w, "actionFolders");
                pnFolders(&o, map, true);
                pnItems(&o, items);
                { PjScripts scripts = pjScriptsOf(c, ws->solution->directory, ws->solution->automation, items); pnAutomation(&o, &scripts, ws->solution->automation); }
            }
            pkWEnd(w, '}');
        } else pkWRaw(w, "null");
        pnStr(&o, "startup", startup ? startup->project->name : NULL);
        for (i = 0; i < order->count; i++) fcListAdd(c, names, (void*)((PjLoaded*)order->items[i])->project->name);
        pnStrs(&o, "buildOrder", names);
        pkWName(w, "projects");
        pkWStart(w, '[');
        for (i = 0; i < ws->members->count; i++) pnProject(&o, ws, (PjLoaded*)ws->members->items[i]);
        pkWEnd(w, ']');
        pkWName(w, "generators");
        gxWriteTable(c, w, pnPathCb, &o);
        pkWEnd(w, '}');
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
        fprintf(stderr, "%s\n", c->err.message);
        result = 1;
    } FC_END_TRY;
    pjPlanNoGenerate = false;
    if (result == 0) { fcBufChar(&o.w.b, '\n'); fwrite(o.w.b.p, 1, o.w.b.len, stdout); }
    fcBufFree(&o.w.b);
    fcCtxFree(c);
    return result;
}
