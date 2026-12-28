/* native/forge/tools/autoresources.c - `Resources` of the options of a build script (docs/tools/automation.md): files that go into the program under a name -
 * the payload of an installer. They are a list of pairs, a name and the full path of its file, and travel as `resources` of AuAsk, TcOptions, PjPublishOptions and
 * PjSettings to the link (project/linkplan.c). Part of automation.c. */

static void auJsonStr(FcBuf* b, const char* name, const char* value);
static void auJsonRaw(FcBuf* b, const char* name, const char* text);
/* the resources a call gives; NULL: good */
static const char* auResourcesOf(const AuCall* call, const FjValue* v, FcList** out) {
    FcCtx* c = au.c;
    const FjValue* l = fjProp(v, "resources");
    int i, k;
    *out = NULL;
    if (!l || l->kind != FJK_OBJECT || l->items->count == 0) return NULL;
    *out = fcListNew(c);
    for (i = 0; i < l->items->count; i++) {
        const char* name = (const char*)l->names->items[i];
        const char* file = ((const FjValue*)l->items->items[i])->text;
        const char* problem;
        if (!*pjTrim(c, name) || pjHasControl(name)) return "a resource needs a name.";
        if (fcStartsWith(name, "fire:")) return fcFmt(c, "'%s' is no name for a resource: those with 'fire:' are forge's.", name);
        if (!file || !*file) return fcFmt(c, "the resource '%s' has no file.", name);
        file = pjFull(c, file, call->owner->directory);
        if ((problem = auPathProblem(call, file, false)) != NULL) return fcFmt(c, "the resource '%s': %s", name, problem);
        if (!nbFileExists(file)) return fcFmt(c, "the resource '%s': the file '%s' does not exist.", name, file);
        for (k = 0; k < (*out)->count; k += 2) if (strcmp((const char*)(*out)->items[k], name) > 0) break;   /* (in the order of the names) */
        fcListInsert(c, *out, k, (void*)file);
        fcListInsert(c, *out, k, (void*)name);
    }
    return NULL;
}
/* what tells two builds with resources apart */
static void auResourcesKey(FcBuf* b, const FcList* l) {
    struct stat st;
    int i;
    for (i = 0; l && i + 1 < l->count; i += 2) {
        const char* file = (const char*)l->items[i + 1];
        bool there = stat(file, &st) == 0;
        fcBufFmt(b, "|%s=%s,%lld,%lld", (const char*)l->items[i], file, there ? (long long)st.st_size : -1LL, there ? (long long)pjMtimeTicks(&st) : 0LL);
    }
}
static void auJsonResources(FcBuf* b, const FcList* l) {
    int i;
    auJsonRaw(b, "resources", "{");
    for (i = 0; l && i + 1 < l->count; i += 2) auJsonStr(b, (const char*)l->items[i], (const char*)l->items[i + 1]);
    fcBufChar(b, '}');
}
/* The step of `run`, `test` and `bytecode` comes after the script: it gets the resources of the script's Build() (tcPlanOptions). Kept beyond the context of the
 * scripts, which ends before the program is compiled. */
static void auStepResources(const PjLoaded* p, const FcList* l) {
    int i;
    for (i = 0; i < tcStepResourceCount; i++) free(tcStepResources[i]);
    free(tcStepResources);
    free(tcStepProject);
    tcStepResources = NULL; tcStepProject = NULL; tcStepResourceCount = 0;
    if (!p || !l || l->count == 0) return;
    tcStepResources = (char**)malloc(sizeof(char*) * (size_t)l->count);
    if (!tcStepResources) fbOutOfMemory();
    for (i = 0; i < l->count; i++) tcStepResources[i] = strdup((const char*)l->items[i]);
    tcStepResourceCount = l->count;
    tcStepProject = strdup(p->project->filePath);
}
