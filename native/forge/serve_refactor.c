/* native/forge/serve_refactor.c - refactoring of `forge serve` (F1 of ROADMAP_IDE, additive): the places of a declaration in a scope (project, solution, a folder),
 * `rename` (classes, interfaces, enums and their members, members of classes, namespaces, locals) and `move` (a type into another namespace). The server
 * changes nothing: it answers with the edits (docs/spec/FORGE_SERVE.md "Refactoring"); the client applies them. Included by serve_nav.c.
 *
 * The places are found on the tokens of the index (never in the text): a name is the same declaration when the index of its file resolves it to it. What
 * is not a token - the name in a string, in a comment, in the markup of a .fxml - is counted as a hint (`hints`); the handlers, the namespace attribute and
 * the `{Expr ...}` of the .fxml files of the projects are edits (`markup`). Files of the scope that belong to no project are searched on their tokens
 * without resolution (`loose`: candidates the client may take or leave). */

static void svDeclarations(SvIndex* x, FcBuf* b);

#define SV_SCOPE_PROJECT 0
#define SV_SCOPE_SOLUTION 1
#define SV_SCOPE_PATH 2

/* one place to change: a stretch of a file (UTF-16 units); newText: the text that replaces it (NULL: the new name of a rename) */
typedef struct SvEdit { const char* path; int offset, length, line, column; const char* newText; const char* kind; } SvEdit;

typedef struct SvScope {
    int kind;
    const char* root;           /* path: the folder, as given */
    SvProject** extra;          /* path: the projects below the root that the client did not send (planned here) */
    int nextra;
    FcList* visited;            /* out: the files that were searched (const char*) */
    FcList* dirs;               /* out: the folders of the projects that were searched (const char*) */
    int projects;               /* out: how many projects were searched */
    FcList* skipped;            /* out: project files below the root that could not be planned */
} SvScope;

/* ---- paths ---- */
static char svPathChar(char c) {
    if (c == '\\') return '/';
#ifdef _WIN32
    if (c >= 'A' && c <= 'Z') return (char)(c - 'A' + 'a');
#endif
    return c;
}
/* `path` is `root` or below it */
static bool svUnderRoot(const char* path, const char* root) {
    size_t n, i;
    if (!path || !root || !root[0]) return false;
    n = strlen(root);
    while (n > 1 && (root[n - 1] == '/' || root[n - 1] == '\\')) n--;
    if (strlen(path) < n) return false;
    for (i = 0; i < n; i++) if (svPathChar(path[i]) != svPathChar(root[i])) return false;
    return path[n] == 0 || path[n] == '/' || path[n] == '\\' || n == 1;
}

static int svCmpStr(const void* a, const void* b) { return strcmp(*(const char* const*)a, *(const char* const*)b); }

typedef struct SvWalk { FcList* projects; FcList* codes; FcList* markups; } SvWalk;
static bool svIsCodeName(const char* n) { return fcEndsWith(n, ".fire") || fcEndsWith(n, ".script") || fcEndsWith(n, ".fi") || fcEndsWith(n, ".fic"); }
/* every project file, code file and markup file below `dir` (not bin, obj, .git, node_modules, hidden folders), in order */
static void svWalkRoot(FcCtx* c, const char* dir, int depth, SvWalk* w) {
    FcList* files = fcListNew(c);
    FcList* folders = fcListNew(c);
    int i;
    if (depth > 32) return;
    pjEnumerate(c, dir, files, folders);
    if (files->count > 1) qsort(files->items, (size_t)files->count, sizeof(void*), svCmpStr);
    if (folders->count > 1) qsort(folders->items, (size_t)folders->count, sizeof(void*), svCmpStr);
    for (i = 0; i < files->count; i++) {
        const char* name = (const char*)files->items[i];
        const char* full = nbCombine(c, dir, name);
        if (fcEndsWith(name, ".fireproj")) fcListAdd(c, w->projects, (void*)full);
        else if (svIsCodeName(name)) fcListAdd(c, w->codes, (void*)full);
        else if (fcEndsWith(name, ".fxml")) fcListAdd(c, w->markups, (void*)full);
    }
    for (i = 0; i < folders->count; i++) {
        const char* name = (const char*)folders->items[i];
        if (pjIsHiddenName(name)) continue;
        svWalkRoot(c, nbCombine(c, dir, name), depth + 1, w);
    }
}

/* the plan of the project file `file` as a project of the server (not registered; free it with svProjectFree), without running generators: the code files, the
 * libraries it needs; NULL when it cannot be planned */
static SvProject* svPlanProjectFile(const char* file) {
    FcCtx pc;
    FcCtx* c = &pc;
    SvProject* volatile np = NULL;
    int i, k;
    fcCtxInit(c);
    gxInit();
    gxLock();
    FC_TRY(c) {
        PjWorkspace* w = pjWorkspaceOpen(c, file);
        PjLoaded* l = pjSelectProject(w, NULL);
        PjPlan* plan;
        SvProject* q;
        pjPlanNoGenerate = true;
        plan = pjPlanCreate(w, l, true);
        pjPlanNoGenerate = false;
        q = (SvProject*)calloc(1, sizeof *q);
        q->key = svDup(fcFmt(c, "refactor:%s", l->project->filePath));
        q->strict = plan->settings->typeChecking && svEqIC(plan->settings->typeChecking, "strict");
        q->ownImport = l->project->type == PJ_LIBRARY ? svDup(pjImportName(c, l->project)) : NULL;
        q->projectFile = svDup(l->project->filePath);
        q->widths = svWidthsOf(plan->settings->intWidth, plan->settings->floatWidth, plan->settings->arrayWidth, plan->settings->engine, plan->settings->target, q->projectFile);
        q->files = (SvPFile*)calloc((size_t)plan->sources->count + 1, sizeof(SvPFile));
        for (i = 0; i < plan->sources->count; i++) {
            const PjSource* s = (const PjSource*)plan->sources->items[i];
            if (pjIsMarkupFile(s->path) || !svIsCodeName(s->path)) continue;
            q->files[q->nfiles].path = svDup(s->path);
            q->files[q->nfiles].text = svTextFromFile(s->path);
            q->nfiles++;
        }
        q->libs = (SvPLib*)calloc((size_t)plan->libraries->count + 1, sizeof(SvPLib));
        for (i = 0; i < plan->libraries->count; i++) {
            const PjLibrary* lib = (const PjLibrary*)plan->libraries->items[i];
            SvPLib* pl = &q->libs[q->nlibs++];
            pl->import = svDup(lib->importName);
            pl->name = svDup(lib->project->project->name);
            pl->ns = svDup(pjLibraryNamespace(lib));
            pl->projectFile = svDup(lib->project->project->filePath);
            pl->names = (char**)calloc(2, sizeof(char*));
            pl->names[0] = svDup(lib->importName);
            pl->nnames = 1;
            pl->requires = (char**)calloc((size_t)lib->requires->count + 1, sizeof(char*));
            for (k = 0; k < lib->requires->count; k++) pl->requires[pl->nrequires++] = svDup((const char*)lib->requires->items[k]);
            pl->files = (SvPFile*)calloc((size_t)lib->sources->count + 1, sizeof(SvPFile));
            for (k = 0; k < lib->sources->count; k++) {
                const PjSource* s = (const PjSource*)lib->sources->items[k];
                if (pjIsMarkupFile(s->path) || !svIsCodeName(s->path)) continue;
                pl->files[pl->nfiles].path = svDup(s->path);
                pl->files[pl->nfiles].text = svTextFromFile(s->path);
                pl->nfiles++;
            }
        }
        np = q;
    } FC_CATCH(c) {
        pjPlanNoGenerate = false;
    } FC_END_TRY;
    gxUnlock();
    fcCtxFree(c);
    return np;
}

/* ---- the scope of a request ---- */
/* "scope" and "root" of the params: false when they are not what they should be (then `params`) */
static bool svScopeParamsOk(FcJson* params) {
    FcJson* sc = params ? fcJsonGet(params, "scope") : NULL;
    FcJson* root = params ? fcJsonGet(params, "root") : NULL;
    if (sc && sc->kind != FJ_NULL) {
        if (sc->kind != FJ_STR) return false;
        if (strcmp(sc->s, "project") != 0 && strcmp(sc->s, "solution") != 0 && strcmp(sc->s, "path") != 0) return false;
        if (strcmp(sc->s, "path") == 0 && !(root && root->kind == FJ_STR && root->s[0])) return false;
    }
    if (root && root->kind != FJ_NULL && root->kind != FJ_STR) return false;
    return true;
}

static void svScopeOpen(SvServer* S, SvDoc* d, FcJson* params, SvScope* sc) {
    FcCtx* t = S->lang.tmp;
    const char* kind = params ? svJStr(params, "scope") : NULL;
    memset(sc, 0, sizeof *sc);
    sc->kind = kind && strcmp(kind, "project") == 0 ? SV_SCOPE_PROJECT : kind && strcmp(kind, "path") == 0 ? SV_SCOPE_PATH : SV_SCOPE_SOLUTION;
    sc->visited = fcListNew(t);
    sc->dirs = fcListNew(t);
    sc->skipped = fcListNew(t);
    if (sc->kind == SV_SCOPE_PATH) {
        SvWalk w;
        int i, k;
        sc->root = svJStr(params, "root");
        w.projects = fcListNew(t); w.codes = fcListNew(t); w.markups = fcListNew(t);
        svWalkRoot(t, sc->root, 0, &w);
        sc->extra = (SvProject**)fcAlloc(t, sizeof(SvProject*) * (size_t)(w.projects->count + 1));
        for (i = 0; i < w.projects->count; i++) {
            const char* file = (const char*)w.projects->items[i];
            bool known = false;
            SvProject* np;
            for (k = 0; k < S->nprojects && !known; k++) known = S->projects[k]->projectFile && svSamePath(S->projects[k]->projectFile, file);
            if (known) continue;
            np = svPlanProjectFile(file);
            if (np) sc->extra[sc->nextra++] = np; else fcListAdd(t, sc->skipped, (void*)file);
        }
    }
    (void)d;
}
static void svScopeClose(SvScope* sc) {
    int i;
    for (i = 0; i < sc->nextra; i++) svProjectFree(sc->extra[i]);
    sc->nextra = 0;
}

/* ---- the edits ---- */
static void svAddEdit(FcCtx* t, FcList* list, const char* path, int offset, int length, int line, int column, const char* newText, const char* kind) {
    SvEdit* e = (SvEdit*)fcAlloc(t, sizeof *e);
    e->path = fcStr(t, path); e->offset = offset; e->length = length; e->line = line; e->column = column; e->newText = newText; e->kind = kind;
    fcListAdd(t, list, e);
}
static void svEditsJson(FcBuf* b, FcList* list) {
    int i;
    fcBufChar(b, '[');
    for (i = 0; i < list->count; i++) {
        const SvEdit* e = (const SvEdit*)list->items[i];
        if (i) fcBufChar(b, ',');
        fcBufStr(b, "{\"path\":");
        svJsonEsc(b, e->path);
        fcBufFmt(b, ",\"offset\":%d,\"line\":%d,\"column\":%d,\"length\":%d", e->offset, e->line, e->column, e->length);
        if (e->newText) { fcBufStr(b, ",\"newText\":"); svJsonEsc(b, e->newText); }
        if (e->kind) fcBufFmt(b, ",\"kind\":\"%s\"", e->kind);
        fcBufChar(b, '}');
    }
    fcBufChar(b, ']');
}
static void svLineColumn(const uint16_t* s, int len, int offset, int* line, int* column) {
    int i, l = 1, c = 1;
    for (i = 0; i < offset && i < len; i++) { if (s[i] == '\n') { l++; c = 1; } else c++; }
    *line = l; *column = c;
}

/* ---- the files of the scope ---- */
typedef int (*SvScanFn)(SvIndex* x, const char* path, void* arg, int n);
typedef struct SvScanCtx { SvServer* S; SvScope* sc; SvScanFn fn; void* arg; const char* name; FcDict seen; int n; FcCtx* t; } SvScanCtx;

static void svNoteProject(SvScanCtx* c, SvProject* o) {
    c->sc->projects++;
    if (o->projectFile) fcListAdd(c->t, c->sc->dirs, (void*)fcDirectoryName(c->t, o->projectFile));
}
/* one file of a project (or of one of its libraries) as a document: searched when its text has the name and it was not searched */
static void svScanOne(SvScanCtx* c, SvProject* p, SvPLib* lib, int i) {
    const SvPFile* f = lib ? &lib->files[i] : &p->files[i];
    SvIndex* other;
    if (!fcSetAdd(&c->seen, svCanonicalKey(c->t, f->path)) || !svTextHasName(svOverlay(c->S, f), c->name)) return;
    other = lib ? svLibraryFileIndex(c->S, p, lib, i) : svProjectFileIndex(c->S, p, i);
    fcListAdd(c->t, c->sc->visited, (void*)fcStr(c->t, f->path));
    c->n = c->fn(other, f->path, c->arg, c->n);
    svIndexFree(&c->S->lang, other);
}
/* the project `o` as a whole, for the files below the root of a path scope */
static void svScanUnderRoot(SvScanCtx* c, SvProject* o) {
    int i, k;
    bool any = false;
    for (i = 0; i < o->nfiles; i++) if (svUnderRoot(o->files[i].path, c->sc->root)) { svScanOne(c, o, NULL, i); any = true; }
    for (k = 0; k < o->nlibs; k++) for (i = 0; i < o->libs[k].nfiles; i++) if (svUnderRoot(o->libs[k].files[i].path, c->sc->root)) { svScanOne(c, o, &o->libs[k], i); any = true; }
    if (any) svNoteProject(c, o);
}

/* `fn` on the index of the document, then of every other file of the scope whose text has `name` (the open documents' texts count): the files of the
 * document's project; with the solution also the libraries that are projects of it and the other projects that use one of them; with a path also
 * every file below the folder, of the projects the client sent and of those found there. A local name lives in its document only. */
static int svScanScope(SvServer* S, SvDoc* d, SvIndex* x, const SvResolved* target, const char* name, SvScope* sc, SvScanFn fn, void* arg) {
    SvProject* p = svFindProject(S, d->project);
    SvScanCtx c;
    int i, k, q;
    c.S = S; c.sc = sc; c.fn = fn; c.arg = arg; c.name = name; c.n = 0; c.t = S->lang.tmp;
    fcDictInit(c.t, &c.seen, FC_KEY_STR);
    fcSetAdd(&c.seen, svCanonicalKey(c.t, d->path));
    fcListAdd(c.t, sc->visited, (void*)fcStr(c.t, d->path));
    c.n = fn(x, d->path, arg, 0);
    if (!p || target->localTok >= 0) return c.n;
    svNoteProject(&c, p);
    for (i = 0; i < p->nfiles; i++) svScanOne(&c, p, NULL, i);
    if (sc->kind >= SV_SCOPE_SOLUTION) {
        for (k = 0; k < p->nlibs; k++) {
            SvPLib* lib = &p->libs[k];
            bool any = false;
            if (!lib->inSolution) continue;
            for (i = 0; i < lib->nfiles; i++) { svScanOne(&c, p, lib, i); any = true; }
            if (any && lib->projectFile) { sc->projects++; fcListAdd(c.t, sc->dirs, (void*)fcDirectoryName(c.t, lib->projectFile)); }
        }
        /* the other projects of the solution that use a library of it that this project has (or this project, a library) */
        for (q = 0; q < S->nprojects; q++) {
            SvProject* o = S->projects[q];
            bool uses = false;
            if (o == p) continue;
            for (k = 0; k < o->nlibs && !uses; k++) {
                if (p->ownImport && p->projectFile && o->libs[k].projectFile && svSamePath(o->libs[k].projectFile, p->projectFile)) uses = true;
                for (i = 0; i < p->nlibs && !uses; i++)
                    if (p->libs[i].inSolution && p->libs[i].projectFile && o->libs[k].projectFile && svSamePath(p->libs[i].projectFile, o->libs[k].projectFile)) uses = true;
            }
            if (!uses) continue;
            svNoteProject(&c, o);
            for (i = 0; i < o->nfiles; i++) svScanOne(&c, o, NULL, i);
        }
    }
    if (sc->kind == SV_SCOPE_PATH) {
        for (i = 0; i < p->nlibs; i++) if (!p->libs[i].inSolution) {
            int f;
            for (f = 0; f < p->libs[i].nfiles; f++) if (svUnderRoot(p->libs[i].files[f].path, sc->root)) svScanOne(&c, p, &p->libs[i], f);
        }
        for (q = 0; q < S->nprojects; q++) if (S->projects[q] != p) svScanUnderRoot(&c, S->projects[q]);
        for (q = 0; q < sc->nextra; q++) svScanUnderRoot(&c, sc->extra[q]);
    }
    return c.n;
}

/* ---- namespaces ---- */
/* the identifier token `tok` as a segment of a dotted name that is a namespace: the full name of the namespace up to this segment (the key of the index);
 * *isDecl: the name stands in the head of a `namespace` block. NULL: it is not a namespace there. In a head the name is relative to the block around it, in
 * `#using` it is absolute, elsewhere it is looked up from the inside out like every name (a local, a class or an enum of that name hides it). */
static const char* svNamespaceSegmentAt(SvIndex* x, int tok, bool* isDecl) {
    FcCtx* t = x->lang->tmp;
    int s = tok, j, i;
    const char* cand;
    if (isDecl) *isDecl = false;
    if (tok < 0 || tok >= x->ntok || SVTY(x, tok) != TT_Identifier) return NULL;
    while (s >= 2 && SVTY(x, s - 1) == TT_Dot && SVTY(x, s - 2) == TT_Identifier) s -= 2;
    if (s > 0 && SVTY(x, s - 1) == TT_Dot) return NULL;
    j = (tok - s) / 2;
    if (s > 0 && SVTY(x, s - 1) == TT_Namespace) {
        const char* e = svNamespaceAt(x, svTokenOffset(x, s - 1));
        cand = e ? e : "";
        for (i = 0; i <= j; i++) cand = cand[0] ? fcFmt(t, "%s.%s", cand, SVT(x, s + 2 * i)->lexeme) : SVT(x, s + 2 * i)->lexeme;
        if (isDecl) *isDecl = true;
        return cand;
    }
    if (s >= 2 && SVT(x, s - 1)->lexeme && strcmp(SVT(x, s - 1)->lexeme, "using") == 0 && SVTY(x, s - 2) == TT_Hash) {
        cand = "";
        for (i = 0; i <= j; i++) cand = cand[0] ? fcFmt(t, "%s.%s", cand, SVT(x, s + 2 * i)->lexeme) : SVT(x, s + 2 * i)->lexeme;
        return svDictKey(&x->namespaces, cand);
    }
    {
        int kind, off = svTokenOffset(x, s);
        const char* a0 = SVT(x, s)->lexeme;
        const char* P = svNamespaceAt(x, off);
        const char* base = NULL;
        if (svLocalAt(x, s, a0, &kind) >= 0 || svTryFindClass(x, a0, off) || svTryFindEnum(x, a0, off)) return NULL;
        if (!P) P = "";
        for (;;) {
            const char* dot;
            cand = P[0] ? fcFmt(t, "%s.%s", P, a0) : a0;
            if (svDictKey(&x->namespaces, cand)) { base = cand; break; }
            if (!P[0]) break;
            dot = strrchr(P, '.');
            P = dot ? fcStrN(t, P, (size_t)(dot - P)) : "";
        }
        if (!base) return NULL;
        cand = base;
        for (i = 1; i <= j; i++) {
            cand = fcFmt(t, "%s.%s", cand, SVT(x, s + 2 * i)->lexeme);
            if (!svDictKey(&x->namespaces, cand)) return NULL;
        }
        return svDictKey(&x->namespaces, cand);
    }
}

static bool svMkIdent(uint16_t c) { return svNavIdent(c) || c > 127; }
typedef struct SvCollect { const SvResolved* target; const char* targetDoc; const char* name; FcList* edits; FcCtx* t; int decls; } SvCollect;

/* the expressions of the `$"..."` at the token `tok`: every identifier `name` in them that is the name of the target - an identifier alone (looked up as seen
 * from the string: a local, a class, a member of the class, a global) or after `this.`; a name after another dot needs the type of what stands before it, which
 * this does not work out (it stays a hint). */
static int svCollectInterpolated(SvIndex* x, const char* path, SvCollect* c, int tok, int n) {
    const uint16_t* s = x->src;
    int len = x->srcLen, off = svTokenOffset(x, tok), i = off + 2, nl = (int)strlen(c->name);
    if (!(off + 1 < len && s[off] == '$' && s[off + 1] == '"')) return n;
    while (i < len && s[i] != '"' && s[i] != '\n') {
        int depth = 0, a;
        if (s[i] == '\\') { i += 2; continue; }
        if ((s[i] == '{' || s[i] == '}') && i + 1 < len && s[i + 1] == s[i]) { i += 2; continue; }
        if (s[i] != '{') { i++; continue; }
        a = ++i;
        for (; i < len && s[i] != '\n'; i++) {   /* the expression: up to the `}` or the `:` of a format at depth 0 */
            if (s[i] == '"') { i++; while (i < len && s[i] != '"' && s[i] != '\n') { if (s[i] == '\\') i++; i++; } continue; }
            if (s[i] == '(' || s[i] == '[' || s[i] == '{') depth++;
            else if (s[i] == ')' || s[i] == ']') depth--;
            else if (s[i] == '}') { if (depth > 0) depth--; else break; }
            else if (s[i] == ':' && depth == 0) break;
        }
        {
            int e = i, k;
            for (k = a; k + nl <= e; k++) {
                int q;
                SvResolved* r = NULL;
                if (s[k] != (uint16_t)(unsigned char)c->name[0]) continue;
                for (q = 1; q < nl && s[k + q] == (uint16_t)(unsigned char)c->name[q]; q++) { }
                if (q < nl || (k > 0 && svMkIdent(s[k - 1])) || (k + nl < len && svMkIdent(s[k + nl]))) continue;
                {
                    int b = k - 1;
                    while (b >= a && (s[b] == ' ' || s[b] == '\t')) b--;
                    if (b >= a && s[b] == '.') {
                        int w = b - 1, ws;
                        while (w >= a && (s[w] == ' ' || s[w] == '\t')) w--;
                        ws = w;
                        while (ws >= a && svMkIdent(s[ws])) ws--;
                        if (w - ws == 4 && s[ws + 1] == 't' && s[ws + 2] == 'h' && s[ws + 3] == 'i' && s[ws + 4] == 's' && (ws < a || s[ws] != '.')) {
                            const char* cls = svEnclosingClassAt(x, k);
                            SvMember* m = cls ? svNavFindMember(x, cls, c->name) : NULL;
                            if (m) r = svMemberTarget(c->t, m);
                        }
                    } else r = svResolveSymbolAt(x, k, tok);
                }
                if (!r || !svSameDecl(r, path, c->target, c->targetDoc)) continue;
                {
                    int line, col;
                    svLineColumn(s, len, k, &line, &col);
                    svAddEdit(c->t, c->edits, path, k, nl, line, col, NULL, NULL);
                }
                n++;
            }
        }
        if (i < len && s[i] == ':') { while (i < len && s[i] != '}' && s[i] != '\n') i++; }
        if (i < len && s[i] == '}') i++;
    }
    return n;
}

/* every identifier `name` of the index that resolves to the target, as edits */
static int svCollectFn(SvIndex* x, const char* path, void* arg, int n) {
    SvCollect* c = (SvCollect*)arg;
    int i;
    for (i = 0; i < x->ntok; i++) {
        const FcToken* tk = SVT(x, i);
        if (tk->type == TT_InterpolatedStringLiteral && !c->target->nsName) { n = svCollectInterpolated(x, path, c, i, n); continue; }
        if (tk->type != TT_Identifier || strcmp(tk->lexeme, c->name) != 0) continue;
        if (c->target->nsName) {
            bool isDecl;
            const char* got = svNamespaceSegmentAt(x, i, &isDecl);
            if (!got || strcmp(got, c->target->nsName) != 0) continue;
            if (isDecl) c->decls++;
        } else {
            SvResolved* r = svResolveSymbol(x, svTokenOffset(x, i));
            if (!r || !svSameDecl(r, path, c->target, c->targetDoc)) continue;
        }
        svAddEdit(c->t, c->edits, path, svTokenOffset(x, i), tk->length, tk->line, tk->column, NULL, NULL);
        n++;
    }
    return n;
}

/* the places of `target` in the scope of the document: the edits (in the list), the number of declarations of a namespace in *decls */
static void svTargetPlaces(SvServer* S, SvDoc* d, SvIndex* x, const SvResolved* target, const char* name, SvScope* sc, FcList* edits, int* decls) {
    SvCollect c;
    c.target = target; c.targetDoc = d->path; c.name = name; c.edits = edits; c.t = S->lang.tmp; c.decls = 0;
    svScanScope(S, d, x, target, name, sc, svCollectFn, &c);
    if (decls) *decls = c.decls;
}

static void svProjectReferences(SvServer* S, SvDoc* d, SvIndex* x, const SvResolved* target, const char* name, FcBuf* b, int* count) {
    FcList* edits = fcListNew(S->lang.tmp);
    SvScope sc;
    memset(&sc, 0, sizeof sc);
    sc.kind = SV_SCOPE_PROJECT;
    sc.visited = fcListNew(S->lang.tmp);
    sc.dirs = fcListNew(S->lang.tmp);
    if (target && name && !target->include && (!target->text || target->localTok >= 0)) svTargetPlaces(S, d, x, target, name, &sc, edits, NULL);
    svEditsJson(b, edits);
    if (count) *count = edits->count;
}

/* ---- what cannot be renamed ---- */
/* where a declaration is, for a refusal: NULL inside the scope (the document, a file of the project, a library of the solution - with a path also what is
 * below it -, an #include), else a text for the message */
static const char* svOutsideScope(SvServer* S, SvProject* p, const SvScope* sc, const char* prelude, const char* file) {
    FcCtx* t = S->lang.tmp;
    SvPLib* lib;
    if (prelude) return strcmp(prelude, "standard") == 0 ? "the standard library" : fcFmt(t, "the package '%s'", prelude);
    if (!file || svProjectHasFile(p, file)) return NULL;
    if (sc->kind == SV_SCOPE_PATH && svUnderRoot(file, sc->root)) return NULL;
    if (sc->kind == SV_SCOPE_PROJECT) {
        lib = svLibraryOfFile(p, file);
        return lib ? fcFmt(t, "the library '%s', which is not in the project", lib->name ? lib->name : lib->import) : "another project";
    }
    lib = svLibraryOfFile(p, file);
    if (lib && !lib->inSolution) return fcFmt(t, "the library '%s', which is not a project of the solution", lib->name ? lib->name : lib->import);
    return NULL;
}

/* why the declaration `target` (named `name`) cannot be renamed or moved (refused: it is declared outside the scope, or a method or property that it
 * overrides or implements is); NULL: it can */
static const char* svRenameRefusal(SvServer* S, SvDoc* d, SvIndex* x, SvResolved* target, const char* name, const SvScope* sc) {
    FcCtx* t = S->lang.tmp;
    SvProject* p = svFindProject(S, d->project);
    const char* where;
    const char* area = sc->kind == SV_SCOPE_PROJECT ? "project" : sc->kind == SV_SCOPE_PATH ? "scope" : "solution";
    if (target->localTok >= 0 || target->include || target->nsName) return NULL;
    where = svOutsideScope(S, p, sc, target->prelude, target->file);
    if (where) return fcFmt(t, "'%s' is declared in %s - only names declared in the %s can be renamed", name, where, area);
    if (target->member && (target->member->kind == SM_METHOD || target->member->kind == SM_PROPERTY)) {
        bool inPrelude;
        FcDict* family = svMemberFamily(x, target->member, &inPrelude);
        int pass;
        /* named: an interface it implements, else a class it overrides, else any other of its family */
        for (pass = 0; pass < 3; pass++)
            FC_DICT_EACH(family, e) {
                SvClass* k = svClassGet(x, (const char*)e->key);
                const char* how;
                if (!k || strcmp(k->name, target->member->owner) == 0) continue;
                if (pass == 0 && !k->isInterface) continue;
                if (pass == 1 && !svDerivesFrom(x, target->member->owner, k->name)) continue;
                where = svOutsideScope(S, p, sc, k->preludeName, k->source ? k->source->filePath : NULL);
                if (!where) continue;
                how = pass == 0 ? "implements" : pass == 1 ? "overrides" : "belongs with (an override or implementation of the same member)";
                return fcFmt(t, "'%s' %s '%s.%s', which is declared in %s - renaming it would break that; only names declared in the %s can be renamed",
                             name, how, k->name, name, where, area);
            }
    }
    return NULL;
}

/* a name a declaration can get: a letter or `_`, then letters, digits, `_` - not a keyword */
static bool svIsNewName(const char* s) {
    const unsigned char* c = (const unsigned char*)s;
    if (!s || !*s || (*c >= '0' && *c <= '9')) return false;
    for (; *c; c++) if (!(isalnum(*c) || *c == '_' || *c >= 0x80)) return false;
    return !fcIsKeyword(s);
}
/* a namespace name: names joined by dots (the empty text: the global namespace) */
static bool svIsNamespaceName(const char* s) {
    char* copy;
    char* part;
    char* save;
    bool ok = true;
    if (!s) return false;
    if (!s[0]) return true;
    copy = svDup(s);
    for (part = copy; ok;) {
        save = strchr(part, '.');
        if (save) *save = 0;
        if (!svIsNewName(part)) ok = false;
        if (!save) break;
        part = save + 1;
    }
    free(copy);
    return ok;
}

/* ---- names that exist already ---- */
static bool svTypeKeyExists(SvIndex* x, const char* key) {
    SvClass* k = svClassGet(x, key);
    return (k && k->declLine > 0) || fcDictHas(&x->enumDeclLines, key);
}
static const char* svSiblingKey(FcCtx* t, const char* key, const char* simple) {
    const char* dot = strrchr(key, '.');
    return dot ? fcFmt(t, "%.*s.%s", (int)(dot - key), key, simple) : simple;
}
/* why `newName` cannot be the name of the target (it exists in the same place); NULL: it can */
static const char* svRenameConflict(SvIndex* x, const SvResolved* target, const char* newName) {
    FcCtx* t = x->lang->tmp;
    if (target->enumMember) {
        if (svEnumHas(x, target->enumKey, newName)) return fcFmt(t, "'%s' already is a member of the enum '%s'", newName, target->enumKey);
        return NULL;
    }
    if (target->nsName) {
        const char* key = svSiblingKey(t, target->nsName, newName);
        if (svTypeKeyExists(x, key)) return fcFmt(t, "'%s' already is a type - a namespace of that name would clash with it", key);
        FC_DICT_EACH(&x->classes, e) {
            SvClass* k = (SvClass*)e->value;
            if (k->declLine <= 0 || !k->ns || strcmp(k->ns, target->nsName) != 0) continue;
            if (svTypeKeyExists(x, fcFmt(t, "%s.%s", key, k->simpleName)))
                return fcFmt(t, "the namespace '%s' has a type '%s' already, as the namespace '%s' has", key, k->simpleName, target->nsName);
        }
        return NULL;
    }
    if (target->cls || (target->enumKey && !target->enumMember)) {
        const char* old = target->cls ? target->cls->name : target->enumKey;
        const char* key = svSiblingKey(t, old, newName);
        if (svTypeKeyExists(x, key)) return fcFmt(t, "'%s' already exists", key);
        if (svDictKey(&x->namespaces, key)) return fcFmt(t, "'%s' already is a namespace", key);
        return NULL;
    }
    if (target->member && target->localTok < 0) {
        const SvMember* m = target->member;
        SvClass* k = svClassGet(x, m->owner);
        int i;
        if (!k) return NULL;
        for (i = 0; i < k->members->count; i++) {
            const SvMember* o = (const SvMember*)k->members->items[i];
            if (o == m || o->declLine <= 0 || strcmp(o->name, newName) != 0 || o->kind == SM_CONSTRUCTOR) continue;
            if (o->kind == SM_METHOD && m->kind == SM_METHOD && o->paramCount != m->paramCount) continue;
            return fcFmt(t, "'%s' already is a member of '%s'", newName, m->owner);
        }
    }
    return NULL;
}

/* ---- markup (.fxml): handlers, the namespace of the code behind, the code of `{Expr ...}` ---- */
typedef struct SvMkTarget {
    int what;                   /* 1: the handler named `name` of a method of `owner`; 2: a type (`full`); 3: a namespace (`full`) */
    const char* name;           /* the last segment of the name */
    const char* full;
    const char* owner;          /* what 1: the class of the method */
    const char* moveKey;        /* what 2 of a move: the new full name (the chain is replaced); NULL: a rename */
    SvIndex* x;
    const SvMember* member;     /* what 4: the field or property that is renamed (a `{Binding path}` of a data context that has it) */
    FcList* contexts;           /* what 4: the `SetDataContext(new T(...))` calls of the scope (SvDataContext) */
    const char* ns;             /* what 2 of a rename: the namespace of the class ("" the global one) */
    bool pairNoBase;            /* out, what 2 of a rename: a markup of the scope has the class as its `Class` and no `Base` (it generates `<Class>Base`) */
    bool pairWithBase;          /* out: one has the class as its `Class` and a `Base` of its own */
} SvMkTarget;
/* a call `x.SetDataContext(new T(...))`: the class of x (NULL: not known) and T (NULL: the argument is no `new`) */
typedef struct SvDataContext { const char* receiver; const char* context; } SvDataContext;

static bool svMkId(uint16_t c) { return svNavIdent(c) || c > 127; }
static bool svSegEq(const uint16_t* s, int a, int b, const char* w) {
    int i, n = (int)strlen(w);
    if (b - a != n) return false;
    for (i = 0; i < n; i++) if (s[a + i] != (uint16_t)(unsigned char)w[i]) return false;
    return true;
}
/* the class `owner` is, or derives from, a class named `cls` (a generated class of a markup file: its name only, the index may not know it) */
static bool svOwnerHasBase(SvIndex* x, const char* owner, const char* ns, const char* cls, int depth) {
    SvClass* k = svClassGet(x, owner);
    const char* full = ns && ns[0] ? fcFmt(x->lang->tmp, "%s.%s", ns, cls) : cls;
    int i;
    if (!k || depth > 16) return false;
    if (strcmp(owner, full) == 0) return true;
    for (i = 0; i < k->baseNames->count; i++) {
        const char* b = (const char*)k->baseNames->items[i];
        const char* dot = strrchr(b, '.');
        if (strcmp(b, full) == 0 || strcmp(b, cls) == 0 || (dot && strcmp(dot + 1, cls) == 0)) return true;
    }
    {
        FcList* bases = svResolvedBases(x, k);
        for (i = 0; i < bases->count; i++) if (svOwnerHasBase(x, (const char*)bases->items[i], ns, cls, depth + 1)) return true;
    }
    return false;
}

/* the root element of a markup text: the values of its attributes Class, namespace and Base (as ranges); false: none */
static bool svMkRoot(const uint16_t* s, int n, int* cs, int* ce, int* ns, int* ne, int* bs, int* be) {
    int i = 0;
    *cs = *ce = *ns = *ne = *bs = *be = -1;
    while (i + 1 < n) {
        if (s[i] == '<' && ((s[i + 1] >= 'A' && s[i + 1] <= 'Z') || (s[i + 1] >= 'a' && s[i + 1] <= 'z'))) break;
        if (s[i] == '<' && s[i + 1] == '!' && i + 3 < n && s[i + 2] == '-' && s[i + 3] == '-') {
            i += 4;
            while (i + 2 < n && !(s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>')) i++;
        }
        i++;
    }
    if (i + 1 >= n) return false;
    i++;
    while (i < n && svMkId(s[i])) i++;
    while (i < n && s[i] != '>') {
        int a, b;
        if (s[i] == '"' || s[i] == '\'') {   /* a value */
            uint16_t q = s[i];
            int vs = i + 1, ve = vs;
            while (ve < n && s[ve] != q) ve++;
            i = ve + 1;
            continue;
        }
        if (!svMkId(s[i])) { i++; continue; }
        a = i;
        while (i < n && (svMkId(s[i]) || s[i] == ':' || s[i] == '.' || s[i] == '-')) i++;
        b = i;
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
        if (i < n && s[i] == '=') {
            uint16_t q;
            int vs, ve;
            i++;
            while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
            if (i >= n || (s[i] != '"' && s[i] != '\'')) continue;
            q = s[i]; vs = i + 1; ve = vs;
            while (ve < n && s[ve] != q) ve++;
            if (svSegEq(s, a, b, "Class")) { *cs = vs; *ce = ve; }
            else if (svSegEq(s, a, b, "Base")) { *bs = vs; *be = ve; }
            else if (svSegEq(s, a, b, "namespace") || svSegEq(s, a, b, "Namespace")) { *ns = vs; *ne = ve; }
            i = ve + 1;
        }
    }
    return true;
}

static void svMkEdit(FcCtx* t, FcList* edits, const char* path, const uint16_t* s, int n, int offset, int length, const char* newText) {
    int line, col;
    svLineColumn(s, n, offset, &line, &col);
    svAddEdit(t, edits, path, offset, length, line, col, newText, "markup");
}


/* the calls `SetDataContext(...)` of one code file: the class of the receiver and the type of a `new` argument */
static void svDataContexts(SvIndex* x, FcList* out) {
    FcCtx* t = x->lang->tmp;
    int i;
    for (i = 0; i + 1 < x->ntok; i++) {
        const FcToken* tk = SVT(x, i);
        SvDataContext* d;
        int off = svTokenOffset(x, i), a;
        if (tk->type != TT_Identifier || strcmp(tk->lexeme, "SetDataContext") != 0 || SVTY(x, i + 1) != TT_LParen) continue;
        d = (SvDataContext*)fcAlloc(t, sizeof *d);
        d->receiver = NULL; d->context = NULL;
        if (i >= 2 && SVTY(x, i - 1) == TT_Dot && SVTY(x, i - 2) == TT_This) {
            if (!(i >= 3 && SVTY(x, i - 3) == TT_Dot)) { const char* k = svEnclosingClassAt(x, off); d->receiver = k ? fcStr(t, k) : NULL; }
        } else if (i >= 2 && SVTY(x, i - 1) == TT_Dot && SVTY(x, i - 2) == TT_Identifier) {
            const char* r = SVT(x, i - 2)->lexeme;
            if (i >= 3 && SVTY(x, i - 3) == TT_Dot) r = NULL;
            else if (r && strcmp(r, "this") == 0) { const char* k = svEnclosingClassAt(x, off); d->receiver = k ? fcStr(t, k) : NULL; }
            else if (r) { SvType rt = svResolveName(x, r, off, 0); if (rt.kind == TK_INSTANCE && rt.name) d->receiver = fcStr(t, rt.name); }
        } else if (!(i >= 1 && SVTY(x, i - 1) == TT_Dot)) { const char* k = svEnclosingClassAt(x, off); d->receiver = k ? fcStr(t, k) : NULL; }
        a = i + 2;
        if (a < x->ntok && SVT(x, a)->lexeme && strcmp(SVT(x, a)->lexeme, "take") == 0) a++;
        if (a + 1 < x->ntok && SVTY(x, a) == TT_New && SVTY(x, a + 1) == TT_Identifier) {
            const char* joined = SVT(x, a + 1)->lexeme;
            int q = a + 2;
            while (q + 1 < x->ntok && SVTY(x, q) == TT_Dot && SVTY(x, q + 1) == TT_Identifier) { joined = fcFmt(t, "%s.%s", joined, SVT(x, q + 1)->lexeme); q += 2; }
            if (q < x->ntok && SVTY(x, q) == TT_LParen) { const char* k = svTryFindClass(x, joined, off); d->context = k ? fcStr(t, k) : NULL; }
        }
        fcListAdd(t, out, d);
    }
}
/* the data context of the markup of the class `cls` (in `ns`): the one type that every SetDataContext of it gives; NULL: none is known or they differ */
static const char* svDataContextOf(SvMkTarget* tg, const char* ns, const char* cls) {
    const char* found = NULL;
    int i;
    for (i = 0; tg->contexts && i < tg->contexts->count; i++) {
        const SvDataContext* d = (const SvDataContext*)tg->contexts->items[i];
        if (!d->receiver || !svOwnerHasBase(tg->x, d->receiver, ns, cls, 0)) continue;
        if (!d->context) return NULL;
        if (found && strcmp(found, d->context) != 0) return NULL;
        found = d->context;
    }
    return found;
}
/* whether `pos` of the markup is inside a <DataTemplate>: its bindings are bound to the item of the list, whose type this does not know */
static bool svInDataTemplate(const uint16_t* s, int n, int pos) {
    static const char open[] = "<DataTemplate";
    static const char close[] = "</DataTemplate>";
    int i, depth = 0;
    for (i = 0; i < pos && i < n; i++) {
        int k;
        if (s[i] != '<') continue;
        for (k = 0; open[k] && i + k < n && s[i + k] == (uint16_t)open[k]; k++) { }
        if (!open[k]) { depth++; continue; }
        for (k = 0; close[k] && i + k < n && s[i + k] == (uint16_t)close[k]; k++) { }
        if (!close[k] && depth > 0) depth--;
    }
    return depth > 0;
}
/* the edits of `{Binding a.b.c ...}` for a renamed field or property: the path is walked from the type of the data context of the markup (the types of
 * the members on the way); with `ElementName=`, `RelativeSource=` or inside a data template the type is not known, so the place stays a hint */
static void svBindingEdits(FcCtx* t, const char* path, const SvText* text, SvMkTarget* tg, const char* ctxKey, FcList* edits) {
    const uint16_t* s = text->p;
    int n = text->len, i;
    for (i = 0; i + 9 < n; i++) {
        static const char kw[] = "{Binding";
        int k, a, e, closeAt, depth = 1, segA;
        const char* cls = ctxKey;
        bool element = false;
        for (k = 0; kw[k] && s[i + k] == (uint16_t)kw[k]; k++) { }
        if (kw[k] || !(s[i + 8] == ' ' || s[i + 8] == '\t' || s[i + 8] == '\n' || s[i + 8] == '\r')) continue;
        closeAt = i + 8;
        while (closeAt < n && depth > 0) { if (s[closeAt] == '{') depth++; else if (s[closeAt] == '}') { depth--; if (!depth) break; } closeAt++; }
        if (closeAt >= n) break;
        a = i + 8;
        while (a < closeAt && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' || s[a] == '\r')) a++;
        for (e = a; e + 11 <= closeAt; e++) if (s[e] == 'E' && s[e + 1] == 'l' && svSegEq(s, e, e + 11, "ElementName")) element = true;
        /* (`RelativeSource=`: the path starts at the element it names - itself, its parent, an ancestor - not at the data context) */
        for (e = a; e + 14 <= closeAt; e++) if (s[e] == 'R' && s[e + 1] == 'e' && svSegEq(s, e, e + 14, "RelativeSource")) element = true;
        if (element || svInDataTemplate(s, n, i)) { i = closeAt; continue; }
        e = a;
        while (e < closeAt && (svMkId(s[e]) || s[e] == '.')) e++;
        if (e < closeAt && s[e] != ',' && s[e] != ' ' && s[e] != '\t' && s[e] != '\n' && s[e] != '\r') { i = closeAt; continue; }   /* (`Path=...` and the like) */
        segA = a;
        for (k = a; k <= e && cls; k++) {
            if (k == e || s[k] == '.') {
                const char* seg = fc8FromU16(t, s + segA, k - segA);
                SvMember* m = seg[0] ? svNavFindMember(tg->x, cls, seg) : NULL;
                if (!m) break;
                if (strcmp(m->owner, tg->member->owner) == 0 && strcmp(m->name, tg->member->name) == 0 && m->kind == tg->member->kind) svMkEdit(t, edits, path, s, n, segA, k - segA, NULL);
                cls = m->typeName && !m->typeIsArray ? svTryFindClass(tg->x, m->typeName, -1) : NULL;
                segA = k + 1;
            }
        }
        i = closeAt;
    }
}

/* the edits of one markup file for `tg` */
static void svMarkupEdits(FcCtx* t, const char* path, const SvText* text, SvMkTarget* tg, FcList* edits) {
    const uint16_t* s = text->p;
    int n = text->len, i, cs, ce, ns, ne, bs, be;
    const char* fxNs = "";
    const char* fxCls = "";
    if (!svMkRoot(s, n, &cs, &ce, &ns, &ne, &bs, &be)) return;
    if (ns >= 0) fxNs = fc8FromU16(t, s + ns, ne - ns);
    if (cs >= 0) fxCls = fc8FromU16(t, s + cs, ce - cs);
    if (tg->what == 1) {
        if (!fxCls[0] || !svOwnerHasBase(tg->x, tg->owner, fxNs, fxCls, 0)) return;
        for (i = 0; i < n; i++) {
            int j, k, q, ve;
            uint16_t quote;
            if (s[i] != '=') continue;
            j = i - 1;
            while (j >= 0 && (s[j] == ' ' || s[j] == '\t')) j--;
            k = j;
            while (k >= 0 && svMkId(s[k])) k--;
            if (j - k < 3 || s[k + 1] != 'O' || s[k + 2] != 'n' || !(s[k + 3] >= 'A' && s[k + 3] <= 'Z')) continue;
            q = i + 1;
            while (q < n && (s[q] == ' ' || s[q] == '\t')) q++;
            if (q >= n || (s[q] != '"' && s[q] != '\'')) continue;
            quote = s[q];
            ve = q + 1;
            while (ve < n && s[ve] != quote) ve++;
            if (svSegEq(s, q + 1, ve, tg->name)) svMkEdit(t, edits, path, s, n, q + 1, ve - q - 1, NULL);
        }
        return;
    }
    if (tg->what == 3 && ns >= 0) {   /* the namespace of the code behind: a name from the root */
        int a = ns, seg = 0;
        const char* prefix = "";
        for (i = ns; i <= ne; i++) {
            if (i == ne || s[i] == '.') {
                const char* part = fc8FromU16(t, s + a, i - a);
                prefix = prefix[0] ? fcFmt(t, "%s.%s", prefix, part) : part;
                if (strcmp(prefix, tg->full) == 0 && strcmp(part, tg->name) == 0) svMkEdit(t, edits, path, s, n, a, i - a, NULL);
                a = i + 1;
                seg++;
            }
        }
    }
    if (tg->what == 4) {
        const char* ctx = fxCls[0] ? svDataContextOf(tg, fxNs, fxCls) : NULL;
        if (ctx) svBindingEdits(t, path, text, tg, ctx, edits);
        return;
    }
    if (tg->what != 2 && tg->what != 3) return;
    /* the class of the code behind (`Class`) is the class that is renamed: the markup follows it (the pair stays one, docs/ui/markup.md) */
    if (tg->what == 2 && !tg->moveKey && tg->ns && cs >= 0 && strcmp(fxCls, tg->name) == 0 && strcmp(fxNs, tg->ns) == 0) {
        svMkEdit(t, edits, path, s, n, cs, ce - cs, NULL);
        if (bs >= 0) tg->pairWithBase = true; else tg->pairNoBase = true;
    }
    for (i = 0; i + 5 < n; i++) {   /* {Expr ... } */
        int depth = 1, j;
        if (!(s[i] == '{' && s[i + 1] == 'E' && s[i + 2] == 'x' && s[i + 3] == 'p' && s[i + 4] == 'r' && (s[i + 5] == ' ' || s[i + 5] == '\t' || s[i + 5] == '\n' || s[i + 5] == '\r'))) continue;
        j = i + 6;
        while (j < n && depth > 0) {
            if (s[j] == '"' || s[j] == '\'') {
                uint16_t q = s[j++];
                while (j < n && s[j] != q) j++;
            } else if (s[j] == '{') depth++;
            else if (s[j] == '}') { depth--; if (depth == 0) break; }
            else if (svMkId(s[j]) && !(j > 0 && (svMkId(s[j - 1]) || s[j - 1] == '.'))) {   /* a chain of names */
                int segStart[16], segEnd[16], c = 0, p = j;
                const char* joined = "";
                while (p < n && c < 16) {
                    int a = p;
                    while (p < n && svMkId(s[p])) p++;
                    segStart[c] = a; segEnd[c] = p; c++;
                    if (p + 1 < n && s[p] == '.' && svMkId(s[p + 1])) p++; else break;
                }
                for (int k = 0; k < c; k++) {
                    const char* part = fc8FromU16(t, s + segStart[k], segEnd[k] - segStart[k]);
                    joined = joined[0] ? fcFmt(t, "%s.%s", joined, part) : part;
                    if (tg->what == 3 && strcmp(joined, tg->full) == 0) { svMkEdit(t, edits, path, s, n, segStart[k], segEnd[k] - segStart[k], NULL); break; }
                    if (tg->what == 2) {
                        bool qualified = strcmp(joined, tg->full) == 0;
                        bool shortName = k == 0 && strcmp(joined, tg->name) == 0 && strcmp(fxNs, tg->full) != 0 &&
                                         (strchr(tg->full, '.') ? (strlen(fxNs) == (size_t)(strrchr(tg->full, '.') - tg->full) && strncmp(fxNs, tg->full, strlen(fxNs)) == 0) : !fxNs[0]);
                        if (qualified || shortName) {
                            if (tg->moveKey) svMkEdit(t, edits, path, s, n, segStart[0], segEnd[k] - segStart[0], tg->moveKey);
                            else svMkEdit(t, edits, path, s, n, segStart[k], segEnd[k] - segStart[k], NULL);
                            break;
                        }
                    }
                }
                j = p;
                continue;
            }
            j++;
        }
        i = j;
    }
}

/* every .fxml of the folders of the projects that were searched (with a path: of the whole folder), once each */
static void svMarkupFiles(SvServer* S, const SvScope* sc, FcList* out) {
    FcCtx* t = S->lang.tmp;
    FcDict seen;
    int i, k;
    fcDictInit(t, &seen, FC_KEY_STR);
    if (sc->kind == SV_SCOPE_PATH) {
        SvWalk w;
        w.projects = fcListNew(t); w.codes = fcListNew(t); w.markups = fcListNew(t);
        svWalkRoot(t, sc->root, 0, &w);
        for (i = 0; i < w.markups->count; i++) if (fcSetAdd(&seen, svCanonicalKey(t, (const char*)w.markups->items[i]))) fcListAdd(t, out, w.markups->items[i]);
        return;
    }
    for (i = 0; i < sc->dirs->count; i++) {
        const char* dir = (const char*)sc->dirs->items[i];
        FcList* rel = pjWalk(t, dir);
        for (k = 0; k < rel->count; k++) {
            const char* r = (const char*)rel->items[k];
            const char* full;
            if (!fcEndsWith(r, ".fxml")) continue;
            full = nbCombine(t, dir, r);
            if (fcSetAdd(&seen, svCanonicalKey(t, full))) fcListAdd(t, out, (void*)full);
        }
    }
}
static SvText* svTextOfPath(SvServer* S, const char* path) {
    SvDoc* d = svFindDoc(S, path);
    return d ? svTextRef(d->text) : svTextFromFile(path);
}

/* ---- text in strings and comments, in markup: hints ---- */
static bool svEditedAt(FcList* edits, const char* path, int offset) {
    int i;
    for (i = 0; i < edits->count; i++) { const SvEdit* e = (const SvEdit*)edits->items[i]; if (e->offset <= offset && offset < e->offset + (e->length > 0 ? e->length : 1) && svSamePath(e->path, path)) return true; }
    return false;
}
#define SV_MAX_HINTS 1000
/* the whole-word occurrences of `name` in the strings and comments of a code text (`code`) or anywhere in a markup text, that are no edit */
static int svHintsIn(FcCtx* t, const char* path, const SvText* text, const char* name, bool code, FcList* edits, FcList* hints, int count) {
    const uint16_t* s = text->p;
    int n = text->len, len = (int)strlen(name), i = 0;
    for (; len > 0 && i < n; ) {
        int zoneEnd = -1;
        const char* kind = "markup";
        if (code) {
            if (s[i] == '/' && i + 1 < n && s[i + 1] == '/') { zoneEnd = i; while (zoneEnd < n && s[zoneEnd] != '\n') zoneEnd++; kind = "comment"; }
            else if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') { zoneEnd = i + 2; while (zoneEnd + 1 < n && !(s[zoneEnd] == '*' && s[zoneEnd + 1] == '/')) zoneEnd++; zoneEnd = zoneEnd + 1 < n ? zoneEnd + 2 : n; kind = "comment"; }
            else if (s[i] == '"') { zoneEnd = i + 1; while (zoneEnd < n && s[zoneEnd] != '"' && s[zoneEnd] != '\n') { if (s[zoneEnd] == '\\') zoneEnd++; zoneEnd++; } if (zoneEnd > n) zoneEnd = n; kind = "string"; }
            else if (s[i] == '\'') { int e = i + 1; if (e < n && s[e] == '\\') e++; e += 2; i = e < n ? e : n; continue; }
            else { i++; continue; }
        } else zoneEnd = n;
        {
            int a = code ? i : 0, k;
            for (k = a; k + len <= zoneEnd; k++) {
                int m;
                if (s[k] != (uint16_t)(unsigned char)name[0]) continue;
                for (m = 1; m < len && s[k + m] == (uint16_t)(unsigned char)name[m]; m++) { }
                if (m < len) continue;
                if ((k > 0 && svMkId(s[k - 1])) || (k + len < n && svMkId(s[k + len]))) continue;
                if (svEditedAt(edits, path, k)) continue;
                count++;
                if (hints->count < SV_MAX_HINTS) {
                    int line, col;
                    svLineColumn(s, n, k, &line, &col);
                    svAddEdit(t, hints, path, k, len, line, col, NULL, kind);
                }
            }
        }
        i = code ? (zoneEnd > i ? zoneEnd : i + 1) : n;
        if (i < n && code && s[zoneEnd] == '"') i = zoneEnd + 1;
    }
    return count;
}

/* the candidates in the code files below the root that belong to no project: every identifier of that name (no resolution) */
static void svLooseCandidates(SvServer* S, const SvScope* sc, const char* name, FcList* loose) {
    FcCtx* t = S->lang.tmp;
    SvWalk w;
    FcDict known;
    int i, k, q, f;
    fcDictInit(t, &known, FC_KEY_STR);
    for (q = 0; q < S->nprojects; q++) {
        SvProject* o = S->projects[q];
        for (i = 0; i < o->nfiles; i++) fcSetAdd(&known, svCanonicalKey(t, o->files[i].path));
        for (k = 0; k < o->nlibs; k++) for (f = 0; f < o->libs[k].nfiles; f++) fcSetAdd(&known, svCanonicalKey(t, o->libs[k].files[f].path));
    }
    for (q = 0; q < sc->nextra; q++) {
        SvProject* o = sc->extra[q];
        for (i = 0; i < o->nfiles; i++) fcSetAdd(&known, svCanonicalKey(t, o->files[i].path));
        for (k = 0; k < o->nlibs; k++) for (f = 0; f < o->libs[k].nfiles; f++) fcSetAdd(&known, svCanonicalKey(t, o->libs[k].files[f].path));
    }
    w.projects = fcListNew(t); w.codes = fcListNew(t); w.markups = fcListNew(t);
    svWalkRoot(t, sc->root, 0, &w);
    for (i = 0; i < w.codes->count && loose->count < 2000; i++) {
        const char* path = (const char*)w.codes->items[i];
        SvText* text;
        SvIndex* x;
        int j;
        if (fcDictHas(&known, svCanonicalKey(t, path))) continue;
        text = svTextOfPath(S, path);
        if (!svTextHasName(text, name)) { svTextUnref(text); continue; }
        x = svBuild(&S->lang, text->p, text->len, NULL, NULL, 0);
        for (j = 0; j < x->ntok; j++) {
            const FcToken* tk = SVT(x, j);
            if (tk->type == TT_Identifier && strcmp(tk->lexeme, name) == 0 && loose->count < 2000) svAddEdit(t, loose, path, svTokenOffset(x, j), tk->length, tk->line, tk->column, NULL, "loose");
        }
        svIndexFree(&S->lang, x);
        svTextUnref(text);
    }
}

/* the fields that follow `edits` in the answer of a refactoring asked with a scope: what was searched, the hints, the loose candidates */
static void svRefactorExtras(SvServer* S, FcBuf* b, const SvScope* sc, FcList* edits, FcList* hints, int hintCount, FcList* loose) {
    static const char* const names[] = { "project", "solution", "path" };
    int i;
    fcBufFmt(b, ",\"scope\":\"%s\"", names[sc->kind]);
    if (sc->root) { fcBufStr(b, ",\"root\":"); svJsonEsc(b, sc->root); }
    fcBufFmt(b, ",\"files\":%d,\"projects\":%d,\"hintCount\":%d,\"hints\":", sc->visited->count, sc->projects, hintCount);
    svEditsJson(b, hints);
    fcBufStr(b, ",\"loose\":");
    svEditsJson(b, loose);
    fcBufStr(b, ",\"skipped\":[");
    for (i = 0; i < sc->skipped->count; i++) { if (i) fcBufChar(b, ','); svJsonEsc(b, (const char*)sc->skipped->items[i]); }
    fcBufChar(b, ']');
    (void)S; (void)edits;
}

/* the markup edits and the hints for the target of a refactoring, after the edits of the code */
/* the SetDataContext calls of the code files of the scope's projects whose text has them (for the bindings of a renamed member) */
static void svScopeDataContexts(SvServer* S, const SvScope* sc, SvMkTarget* tg) {
    FcCtx* t = S->lang.tmp;
    int q, i, total = S->nprojects + sc->nextra;
    tg->contexts = fcListNew(t);
    for (q = 0; q < total; q++) {
        SvProject* o = q < S->nprojects ? S->projects[q] : sc->extra[q - S->nprojects];
        for (i = 0; i < o->nfiles; i++) {
            SvIndex* other;
            if (!svTextHasName(svOverlay(S, &o->files[i]), "SetDataContext")) continue;
            other = svProjectFileIndex(S, o, i);
            svDataContexts(other, tg->contexts);
            /* (the index goes on living in the cache of the server: the entries above point into the temporary memory, not into it) */
            svIndexFree(&S->lang, other);
        }
    }
}

static int svMarkupAndHints(SvServer* S, const SvScope* sc, SvMkTarget* tg, const char* name, FcList* edits, FcList* hints) {
    FcCtx* t = S->lang.tmp;
    FcList* fx = fcListNew(t);
    int i, count = 0, codeEdits = edits->count;
    svMarkupFiles(S, sc, fx);
    if (tg && tg->what == 4) svScopeDataContexts(S, sc, tg);
    for (i = 0; i < fx->count; i++) {
        const char* path = (const char*)fx->items[i];
        SvText* text = svTextOfPath(S, path);
        if (tg && svTextHasName(text, name)) svMarkupEdits(t, path, text, tg, edits);
        svTextUnref(text);
    }
    for (i = 0; i < sc->visited->count; i++) {
        const char* path = (const char*)sc->visited->items[i];
        SvText* text;
        if (fcEndsWith(path, ".fxml")) continue;   /* (a markup file of the project: its hints come below, once) */
        text = svTextOfPath(S, path);
        count = svHintsIn(t, path, text, name, true, edits, hints, count);
        svTextUnref(text);
    }
    for (i = 0; i < fx->count; i++) {
        const char* path = (const char*)fx->items[i];
        SvText* text = svTextOfPath(S, path);
        count = svHintsIn(t, path, text, name, false, edits, hints, count);
        svTextUnref(text);
    }
    (void)codeEdits;
    return count;
}

/* ---- the base class a markup generates for its code behind (`<Class>Base`) ----
 * The generated class is no declaration of the index: its places are the identifiers of that name (or `Ns.Name` with the namespace of the class) in the
 * code files of the scope that resolve to nothing else - no member, local, enum or declared class of that name. */
typedef struct SvBaseCollect { const char* oldBase; const char* newBase; const char* ns; FcList* edits; FcCtx* t; } SvBaseCollect;
static int svBaseCollectFn(SvIndex* x, const char* path, void* arg, int n) {
    SvBaseCollect* c = (SvBaseCollect*)arg;
    int i;
    if (fcEndsWith(path, ".fxml")) return n;
    for (i = 0; i < x->ntok; i++) {
        const FcToken* tk = SVT(x, i);
        SvResolved* r;
        if (tk->type != TT_Identifier || strcmp(tk->lexeme, c->oldBase) != 0) continue;
        if (i >= 1 && SVTY(x, i - 1) == TT_Dot) {   /* qualified: only with the namespace of the class */
            int q = i - 1, k;
            const char* qual = "";
            while (q >= 1 && SVTY(x, q) == TT_Dot && SVTY(x, q - 1) == TT_Identifier) q -= 2;
            if (q >= 0 && SVTY(x, q) == TT_Dot) continue;
            for (k = q + 1; k <= i - 2; k += 2) qual = qual[0] ? fcFmt(c->t, "%s.%s", qual, SVT(x, k)->lexeme) : SVT(x, k)->lexeme;
            if (strncmp(qual, "global.", 7) == 0) qual += 7;
            else if (strcmp(qual, "global") == 0) qual = "";
            if (strcmp(qual, c->ns) != 0) continue;
        }
        r = svResolveSymbol(x, svTokenOffset(x, i));
        if (r && (r->member || r->localTok >= 0 || r->enumKey || r->nsName || (r->cls && !r->cls->isGenerated && r->cls->declLine > 0))) continue;
        svAddEdit(c->t, c->edits, path, svTokenOffset(x, i), tk->length, tk->line, tk->column, c->newBase, NULL);
        n++;
    }
    return n;
}
/* a rename of the class `target` (`name` -> `newName`) whose markup generates its base: is the base `<name>Base` the generated one? (a markup of the scope has
 * the class as `Class` without `Base`, or the class derives from `<name>Base` and no class of that name is declared - the markup is not in the scope, or its
 * `Class` was changed already). Its places get `<newName>Base`; NULL, or why not (that name exists). */
static const char* svRenameGeneratedBase(SvServer* S, SvDoc* d, SvIndex* x, const SvResolved* target, const char* name, const char* newName, const SvScope* sc,
                                         const SvMkTarget* tg, FcList* edits) {
    FcCtx* t = S->lang.tmp;
    const char* oldBase = fcFmt(t, "%sBase", name);
    const char* newBase = fcFmt(t, "%sBase", newName);
    const char* key;
    bool derives = false;
    int i;
    for (i = 0; target->cls->baseNames && i < target->cls->baseNames->count; i++) {
        const char* b = (const char*)target->cls->baseNames->items[i];
        const char* dot = strrchr(b, '.');
        if (strcmp(dot ? dot + 1 : b, oldBase) == 0) {
            const char* k = svTryFindClass(x, b, -1);
            SvClass* bk = k ? svClassGet(x, k) : NULL;
            if (!bk || bk->isGenerated || bk->declLine <= 0) derives = true;
        }
    }
    if (!tg->pairNoBase && !(derives && !tg->pairWithBase)) return NULL;
    key = tg->ns[0] ? fcFmt(t, "%s.%s", tg->ns, newBase) : newBase;
    if (svTypeKeyExists(x, key)) return fcFmt(t, "'%s' already exists - the markup of '%s' generates its base class under that name", key, newName);
    {
        SvScope two = *sc;
        SvBaseCollect c;
        two.visited = fcListNew(t);
        two.dirs = fcListNew(t);
        c.oldBase = oldBase; c.newBase = newBase; c.ns = tg->ns; c.edits = edits; c.t = t;
        svScanScope(S, d, x, target, oldBase, &two, svBaseCollectFn, &c);
    }
    return NULL;
}

static const char* svKindOf(const SvResolved* r) {
    if (r->nsName) return "namespace";
    if (r->enumMember) return "enumMember";
    if (r->localTok >= 0) return r->localKind == SV_LOCAL_PARAMETER ? "parameter" : r->localKind == SV_LOCAL_GLOBAL ? "global" : r->localKind == SV_LOCAL_LAMBDA ? "lambdaParameter" : "local";
    if (r->member) return r->member->kind == SM_METHOD ? "method" : r->member->kind == SM_CONSTRUCTOR ? "constructor" : r->member->kind == SM_PROPERTY ? "property" : "field";
    if (r->cls) return r->cls->isInterface ? "interface" : "class";
    return "enum";
}

/* rename: the declaration under `offset` and every place of it in the scope - or null (no name there, a name of a prelude, an #include, a lambda
 * parameter, a generated class). Asked with `scope` the answer has more: what was searched, the markup edits, the hints, the loose candidates. */
static void svRename(SvServer* S, SvDoc* d, SvIndex* x, int offset, FcJson* params, bool hierarchy, FcBuf* b) {
    FcCtx* t = S->lang.tmp;
    const char* newName = svJStr(params, "newName");
    bool full = params && fcJsonGet(params, "scope") && fcJsonGet(params, "scope")->kind == FJ_STR;
    int idStart, tok, decls = 0, hintCount = 0;
    const char* name = svReadIdentifierAt(x, offset, &idStart);
    const char* nsFull = NULL;
    const char* problem = NULL;
    const char* why = NULL;
    SvResolved* target;
    SvScope sc;
    FcList* edits;
    FcList* hints = fcListNew(t);
    FcList* loose = fcListNew(t);
    tok = name ? svFindTokenIndex(x, idStart) : -1;
    if (tok >= 0) nsFull = svNamespaceSegmentAt(x, tok, NULL);
    if (nsFull) { target = svResolvedNew(t, NULL, 1, NULL); target->nsName = nsFull; }
    else target = svResolveSymbol(x, offset);
    svWithFamily(x, target, hierarchy);
    if (!target || !name || target->include || (target->text && target->localTok < 0) || (!target->prelude && target->line <= 0) || (target->cls && target->cls->isGenerated)) {
        fcBufStr(b, "null");
        return;
    }
    svScopeOpen(S, d, params, &sc);
    edits = fcListNew(t);
    problem = svRenameRefusal(S, d, x, target, name, &sc);
    if (!problem && target->nsName && fcDictHas(&svPreludeIndex(&S->lang)->namespaces, target->nsName)) problem = fcFmt(t, "'%s' is a namespace of the standard library - only names declared in the scope can be renamed", target->nsName);
    if (!problem) why = svRenameConflict(x, target, newName);
    if (!problem && !why) {
        svTargetPlaces(S, d, x, target, name, &sc, edits, &decls);
        if (target->nsName && decls == 0) { problem = fcFmt(t, "the namespace '%s' is not declared in the scope - only names declared in the scope can be renamed", target->nsName); edits->count = 0; }
    }
    if (!problem && !why && full) {
        SvMkTarget tg;
        memset(&tg, 0, sizeof tg);
        tg.x = x; tg.name = name;
        if (target->member && target->member->kind == SM_METHOD) { tg.what = 1; tg.owner = target->member->owner; }
        else if (target->cls) {
            const char* dot = strrchr(target->cls->name, '.');
            tg.what = 2; tg.full = target->cls->name;
            tg.ns = dot ? fcStrN(t, target->cls->name, (size_t)(dot - target->cls->name)) : "";
        }
        else if (target->enumKey && !target->enumMember) { tg.what = 2; tg.full = target->enumKey; }
        else if (target->nsName) { tg.what = 3; tg.full = target->nsName; }
        else if (target->member && target->localTok < 0 && (target->member->kind == SM_FIELD || target->member->kind == SM_PROPERTY)) { tg.what = 4; tg.member = target->member; }
        hintCount = svMarkupAndHints(S, &sc, tg.what ? &tg : NULL, name, edits, hints);
        if (target->cls && tg.what == 2) {   /* the code behind of a markup: its generated base follows the class */
            why = svRenameGeneratedBase(S, d, x, target, name, newName, &sc, &tg, edits);
            if (why) edits->count = 0;
        }
        if (sc.kind == SV_SCOPE_PATH && target->localTok < 0) svLooseCandidates(S, &sc, name, loose);
    }
    fcBufStr(b, "{\"name\":");
    svJsonEsc(b, name);
    fcBufStr(b, ",\"newName\":");
    svJsonEsc(b, newName);
    fcBufChar(b, ',');
    svTargetJson(S, d, target, b);
    if (problem || why) fcBufStr(b, ",\"count\":0,\"edits\":[]");
    else { fcBufFmt(b, ",\"count\":%d,\"edits\":", edits->count); svEditsJson(b, edits); }
    if (problem) { fcBufStr(b, ",\"refused\":"); svJsonEsc(b, problem); }
    if (why) { fcBufStr(b, ",\"conflict\":"); svJsonEsc(b, why); }
    if (full) {
        fcBufFmt(b, ",\"kind\":\"%s\"", svKindOf(target));
        if (problem || why) { edits->count = 0; hints->count = 0; loose->count = 0; hintCount = 0; }
        svRefactorExtras(S, b, &sc, edits, hints, hintCount, loose);
    }
    fcBufChar(b, '}');
    svScopeClose(&sc);
}

/* ---- move: a type into another namespace ----
 * The declaration (with its comment lines and attributes) leaves the namespace blocks it stands in - blocks that stay empty go - and goes into a block of
 * the new namespace at the end of the file; a file that holds only that declaration in one block keeps it where it is and gets the new name in the head of
 * the block. Every place that names the type is written so that it still means it: the short name where the new namespace is visible (the place is in it or in
 * a namespace below it, or - for the name of a type, not for a static member or a value - the file has `#using` of it), else the full name. What the moved
 * declaration names of its old surroundings (types of its old namespace and of the namespaces around it) is written in full where the new namespace does not
 * see it. Names of other files of the library `#import`s and the like keep their way. */

typedef struct SvMoveCtx {
    const char* declPath;       /* the file of the declaration */
    const char* key;            /* the full name of the type */
    const char* simple;
    const char* oldNs;
    const char* newNs;
    const char* newKey;
    const char* kind;           /* the kind of declaration (`declarations`) */
    FcList* edits;
    FcCtx* t;
    bool declSeen;
    bool inPlace;
    const char* problem;        /* why it cannot be done (the declaration was not found, #if lines) */
    const char* conflict;       /* the first place where the move would change what a name means (E4062, a name that hides the new prefix) */
} SvMoveCtx;

static bool svNsVisible(const char* useNs, const char* ns) {
    size_t n = strlen(ns);
    if (!n) return true;
    return strcmp(useNs, ns) == 0 || (strlen(useNs) > n && strncmp(useNs, ns, n) == 0 && useNs[n] == '.');
}
/* `name` (as written) seen from the namespace `ns` and the `#using`s of the index, strictly: the key of the type it means, or NULL */
static const char* svVisibleType(SvIndex* x, const char* name, const char* ns, FcList* usings) {
    FcCtx* t = x->lang->tmp;
    const char* P = ns ? ns : "";
    int i;
    for (;;) {
        const char* dot;
        const char* cand = P[0] ? fcFmt(t, "%s.%s", P, name) : name;
        if (svTypeKeyExists(x, cand)) return cand;
        if (!P[0]) break;
        dot = strrchr(P, '.');
        P = dot ? fcStrN(t, P, (size_t)(dot - P)) : "";
    }
    for (i = 0; i < usings->count; i++) {
        const char* cand = fcFmt(t, "%s.%s", (const char*)usings->items[i], name);
        if (svTypeKeyExists(x, cand)) return cand;
    }
    return NULL;
}
static const char* svParentNs(FcCtx* t, const char* ns) { const char* dot = strrchr(ns, '.'); return dot ? fcStrN(t, ns, (size_t)(dot - ns)) : ""; }
static const char* svNsOfKey(FcCtx* t, const char* key) { return svParentNs(t, key); }
/* `anc` is `ns` or a namespace around it */
static bool svNsAround(const char* anc, const char* ns) { return anc[0] && svNsVisible(ns, anc); }

/* a range of a text that goes (UTF-16 units) */
typedef struct SvCut { int a, b; } SvCut;
static void svCutAdd(SvCut* cuts, int* n, int a, int b) {
    int i, k = 0;
    for (i = 0; i < *n; i++) if (!(cuts[i].a >= a && cuts[i].b <= b)) cuts[k++] = cuts[i];
    *n = k;
    cuts[(*n)++] = (SvCut){ a, b };
}
static bool svBlankIn(const uint16_t* s, int a, int b, const SvCut* cuts, int n) {
    int i, k;
    for (i = a; i < b; i++) {
        bool cut = false;
        for (k = 0; k < n && !cut; k++) cut = i >= cuts[k].a && i < cuts[k].b;
        if (cut) continue;
        if (!(s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) return false;
    }
    return true;
}
static int svLineStartAt(const uint16_t* s, int i) { while (i > 0 && s[i - 1] != '\n') i--; return i; }
static bool svBlankRange(const uint16_t* s, int a, int b) { SvCut none = { 0, 0 }; return svBlankIn(s, a, b, &none, 0); }
/* the end of the line of `i` after its break; i itself when something stands between */
static int svAfterLine(const uint16_t* s, int len, int i) {
    int e = i;
    while (e < len && s[e] != '\n') e++;
    if (!svBlankRange(s, i, e)) return i;
    return e < len ? e + 1 : e;
}

/* the declaration `simple` of the namespace `oldNs` among the items of `declarations`; its slice, namespace blocks and the number of items */
typedef struct SvDeclFound { FcJson* item; int count; bool conditional; } SvDeclFound;
static bool svFindDecl(SvIndex* x, const char* simple, const char* oldNs, SvDeclFound* out) {
    FcCtx* t = x->lang->tmp;
    FcBuf db = {0};
    FcJsonReader jr;
    FcJson* root;
    FcJson* items;
    int i, k;
    fcBufStr(&db, "");
    svDeclarations(x, &db);
    jr.c = t; jr.p = db.p; jr.bad = false;
    root = fcJsonValue(&jr);
    fcBufFree(&db);
    if (!root || jr.bad) return false;
    items = fcJsonGet(root, "items");
    out->conditional = svJBool(root, "conditional");
    out->item = NULL;
    out->count = items && items->items ? items->items->count : 0;
    if (!items || !items->items) return false;
    for (i = 0; i < items->items->count; i++) {
        FcJson* it = (FcJson*)items->items->items[i];
        FcJson* nss = fcJsonGet(it, "namespaces");
        const char* kind = svJStr(it, "kind");
        const char* full = "";
        if (!kind || strcmp(kind, "extension") == 0 || strcmp(kind, "unit") == 0 || strcmp(svJStr(it, "name"), simple) != 0) continue;
        for (k = 0; nss && nss->items && k < nss->items->count; k++) {
            const char* part = svJStr((FcJson*)nss->items->items[k], "name");
            full = full[0] ? fcFmt(t, "%s.%s", full, part) : part;
        }
        if (strcmp(full, oldNs) == 0) { out->item = it; return true; }
    }
    return false;
}
static int svJInt(FcJson* o, const char* key) { double n = 0; svJNum(o, key, &n); return (int)n; }

/* the indentation of the first line of `text` taken off every line (as far as each has it), then `indent` put before every line that is not empty */
static const char* svReindent(FcCtx* t, const char* text, const char* eol, int indent) {
    FcBuf out = {0};
    const char* p = text;
    int base = 0, k;
    fcBufStr(&out, "");
    while (text[base] == ' ' || text[base] == '\t') base++;
    while (*p) {
        const char* e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        size_t cut = 0;
        bool blank = true;
        size_t q;
        for (q = 0; q < len; q++) if (!(p[q] == ' ' || p[q] == '\t' || p[q] == '\r')) { blank = false; break; }
        while (cut < len && cut < (size_t)base && (p[cut] == ' ' || p[cut] == '\t')) cut++;
        if (!blank) for (k = 0; k < indent; k++) fcBufChar(&out, ' ');
        { size_t l2 = len; if (l2 > cut && p[l2 - 1] == '\r') l2--; fcBufStr(&out, fcStrN(t, p + cut, l2 - cut)); }
        if (e) fcBufStr(&out, eol);
        p = e ? e + 1 : p + len;
    }
    return fcBufDone(t, &out);
}


/* ---- what the language says after the move (checks only: no new rules) ----
 * A name is looked up from the inside out: the namespace the code stands in and the ones around it, the global names, then the `#using` namespaces; two
 * `#using` namespaces that both have the name make it ambiguous (E4062). After the move the type has its new key and the old one is gone: a short name that
 * stays short must still find the same type, a full name that is written must not start with a name that something nearer hides. */
static bool svTypeAfter(SvIndex* x, const SvMoveCtx* c, const char* cand) {
    if (strcmp(cand, c->newKey) == 0) return true;
    if (strcmp(cand, c->key) == 0) return false;
    return svTypeKeyExists(x, cand);
}
/* `name` seen from `ns` and `usings` after the move: the key of the type or NULL; *ambiguous: two #using namespaces bring it (*other: the second) */
static const char* svVisibleAfter(SvIndex* x, const SvMoveCtx* c, const char* name, const char* ns, FcList* usings, const char** other, bool* ambiguous) {
    FcCtx* t = x->lang->tmp;
    const char* P = ns ? ns : "";
    const char* first = NULL;
    int i;
    *ambiguous = false;
    for (;;) {
        const char* dot;
        const char* cand = P[0] ? fcFmt(t, "%s.%s", P, name) : name;
        if (svTypeAfter(x, c, cand)) return cand;
        if (!P[0]) break;
        dot = strrchr(P, '.');
        P = dot ? fcStrN(t, P, (size_t)(dot - P)) : "";
    }
    for (i = 0; i < usings->count; i++) {
        const char* cand = fcFmt(t, "%s.%s", (const char*)usings->items[i], name);
        if (!svTypeAfter(x, c, cand)) continue;
        if (!first) first = cand;
        else if (strcmp(first, cand) != 0) { *ambiguous = true; *other = cand; return first; }
    }
    return first;
}
/* the first segment `seg` of a full name written at the token `tok` (offset `off`) means something else there: a local, a parameter, a member of the class, a
 * type of that name, or a namespace of the namespaces around it that has it as a segment - what is named, or NULL */
static const char* svQualifierHidden(SvIndex* x, int tok, int off, const char* seg) {
    FcCtx* t = x->lang->tmp;
    int kind;
    const char* cls;
    const char* P = svNamespaceAt(x, off);
    if (tok >= 0 && svLocalAt(x, tok, seg, &kind) >= 0) return "a local variable or parameter";
    if (svLambdaParameterAt(x, seg, off, 0)) return "a lambda parameter";
    cls = svEnclosingClassAt(x, off);
    if (cls && svNavFindMember(x, cls, seg)) return "a member of the class";
    if (svTryFindClass(x, seg, off) || svTryFindEnum(x, seg, off)) return "a type of that name";
    if (tok >= 0 && svGlobalDecl(x, seg) >= 0) return "a global variable";
    for (P = P ? P : ""; P[0];) {
        const char* dot;
        if (svDictKey(&x->namespaces, fcFmt(t, "%s.%s", P, seg))) return "a namespace of that name in the namespace around it";
        dot = strrchr(P, '.');
        P = dot ? fcStrN(t, P, (size_t)(dot - P)) : "";
    }
    return NULL;
}
static void svMoveConflict(SvMoveCtx* c, const char* path, int line, const char* msg) {
    if (!c->conflict) c->conflict = fcFmt(c->t, "%s (%s, line %d)", msg, path, line);
}

static int svMoveFn(SvIndex* x, const char* path, void* arg, int n) {
    SvMoveCtx* c = (SvMoveCtx*)arg;
    FcCtx* t = c->t;
    bool isDecl = svSamePath(path, c->declPath);
    SvDeclFound df;
    int sliceStart = -1, sliceEnd = -1, i;
    FcList* mine = fcListNew(t);        /* the edits of this file, in order */
    FcList* inSlice = fcListNew(t);
    const uint16_t* s = x->src;
    int len = x->srcLen;
    memset(&df, 0, sizeof df);
    if (isDecl) {
        if (!svFindDecl(x, c->simple, c->oldNs, &df)) { c->problem = "the declaration was not found in its file"; return n; }
        if (df.conditional) { c->problem = "the file has #if lines - which declarations are in cannot be told"; return n; }
        c->declSeen = true;
        c->kind = svJStr(df.item, "kind");
        sliceStart = svJInt(df.item, "commentStart");
        { int ls = svLineStartAt(s, sliceStart); if (svBlankRange(s, ls, sliceStart)) sliceStart = ls; }
        sliceEnd = svAfterLine(s, len, svJInt(df.item, "end"));
        if (sliceEnd == svJInt(df.item, "end")) sliceEnd = svJInt(df.item, "end");
    }
    for (i = 0; i < x->ntok; i++) {
        const FcToken* tk = SVT(x, i);
        int kTok = -1, off = svTokenOffset(x, i);
        const char* a0;
        const char* joined = "";
        const char* foundKey = NULL;
        const char* written = "";
        bool inside = isDecl && off >= sliceStart && off < sliceEnd;
        int kind;
        int gTok = -1, gOff = 0;        /* the `global` before the name, when written */
        if (tk->type != TT_Identifier) continue;
        if (i > 0) {
            FcTokenType pt = SVTY(x, i - 1);
            if (pt == TT_Dot || pt == TT_Class || pt == TT_Actor || pt == TT_Interface || pt == TT_Enum || pt == TT_Namespace || pt == TT_Hash) continue;
            if (SVTY(x, i - 1) == TT_Identifier && (strcmp(SVT(x, i - 1)->lexeme, "frozen") == 0 || strcmp(SVT(x, i - 1)->lexeme, "flag") == 0)) continue;
            /* (on the line of a type before it: this is the name of a declaration `Shape Shape`; `of` and the like come before a type) */
            if (!tk->newlineBefore && pt == TT_Identifier && strcmp(SVT(x, i - 1)->lexeme, "of") != 0 && strcmp(SVT(x, i - 1)->lexeme, "from") != 0 && strcmp(SVT(x, i - 1)->lexeme, "under") != 0) continue;
            if (!tk->newlineBefore && svIsTypeKeyword(pt)) continue;
            if (i > 1 && SVT(x, i - 1)->lexeme && strcmp(SVT(x, i - 1)->lexeme, "using") == 0 && SVTY(x, i - 2) == TT_Hash) continue;
        }
        a0 = tk->lexeme;
        /* `global.Ns.Type`: the language resolves the full name after `global.` (unless a variable `global` is visible) - the run starts after it, and
         * a local or member of the first name does not hide it */
        if (strcmp(a0, "global") == 0 && i + 2 < x->ntok && SVTY(x, i + 1) == TT_Dot && SVTY(x, i + 2) == TT_Identifier && !svQualifierHidden(x, i, off, "global")) {
            gTok = i; gOff = off; i += 2;
            tk = SVT(x, i); off = svTokenOffset(x, i); a0 = tk->lexeme;
            inside = isDecl && off >= sliceStart && off < sliceEnd;
        }
        if (gTok < 0 && svLocalAt(x, i, a0, &kind) >= 0) continue;
        {   /* the longest run `a.b.c` from here, the shortest prefix of it that names a type */
            int q;
            for (q = i; q < x->ntok; ) {
                const char* lex = SVT(x, q)->lexeme;
                joined = joined[0] ? fcFmt(t, "%s.%s", joined, lex) : lex;
                if (!foundKey) {
                    foundKey = svTryFindClass(x, joined, off);
                    if (foundKey) { SvClass* kc = svClassGet(x, foundKey); if (!kc || kc->declLine <= 0) foundKey = NULL; }
                    if (!foundKey) foundKey = svTryFindEnum(x, joined, off);
                    if (foundKey && !fcDictHas(&x->enumDeclLines, foundKey) && !svClassGet(x, foundKey)) foundKey = NULL;
                    if (foundKey) { kTok = q; written = joined; break; }
                }
                if (q + 2 < x->ntok && SVTY(x, q + 1) == TT_Dot && SVTY(x, q + 2) == TT_Identifier) q += 2; else break;
            }
        }
        if (!foundKey) continue;
        if (gTok >= 0) written = fcFmt(t, "global.%s", written);
        {
            int endOff = svTokenOffset(x, kTok) + SVT(x, kTok)->length;
            bool self = strcmp(foundKey, c->key) == 0;
            const char* useNs = inside ? c->newNs : (svNamespaceAt(x, off) ? svNamespaceAt(x, off) : "");
            const char* repl = NULL;
            bool staticAccess = kTok + 1 < x->ntok && SVTY(x, kTok + 1) == TT_Dot;
            if (self) {
                bool shortOk = !c->newNs[0] || svNsVisible(useNs, c->newNs) || (!staticAccess && fcListHasStr(x->usings, c->newNs));
                repl = shortOk ? c->simple : c->newKey;
            } else if (inside) {
                const char* kns = svNsOfKey(t, foundKey);
                bool relative = strchr(written, '.') != NULL || svNsAround(kns, c->oldNs) || strcmp(kns, c->oldNs) == 0;
                if (!relative && !(kns[0] && svNsVisible(c->oldNs, kns))) continue;
                if (!kns[0]) continue;
                { const char* vis = svVisibleType(x, written, c->newNs, x->usings); if (vis && strcmp(vis, foundKey) == 0 && strchr(written, '.') == NULL) continue; }
                repl = foundKey;
            } else {
                /* another type of the same short name: does the name keep meaning it once the moved type is in its place? */
                const char* fs = strrchr(foundKey, '.') ? strrchr(foundKey, '.') + 1 : foundKey;
                if (!c->conflict && strchr(written, '.') == NULL && strcmp(fs, c->simple) == 0) {
                    const char* other = NULL;
                    bool amb = false;
                    const char* got = svVisibleAfter(x, c, written, useNs, x->usings, &other, &amb);
                    if (amb) svMoveConflict(c, path, tk->line, fcFmt(t, "after the move '%s' would be ambiguous (E4062): '%s' and '%s' are both visible", written, got, other));
                    else if (got && strcmp(got, foundKey) != 0) svMoveConflict(c, path, tk->line, fcFmt(t, "after the move '%s' would mean '%s' instead of '%s'", written, got, foundKey));
                }
                continue;
            }
            if (!c->conflict) {
                if (strchr(repl, '.')) {
                    int dotAt = (int)(strchr(repl, '.') - repl);
                    const char* seg = fcStrN(t, repl, (size_t)dotAt);
                    const char* what = gTok >= 0 ? NULL : svQualifierHidden(x, i, off, seg);
                    if (what && strcmp(repl, written) != 0) {
                        /* `global.` puts the full name out of reach of what hides its first part - unless `global` itself is hidden */
                        if (!svQualifierHidden(x, i, off, "global")) repl = fcFmt(t, "global.%s", repl);
                        else svMoveConflict(c, path, tk->line, fcFmt(t, "the name '%s' that '%s' would start with would be hidden by %s at this place, and so would 'global'", seg, repl, what));
                    } else if (gTok >= 0) repl = fcFmt(t, "global.%s", repl);
                } else if (strcmp(repl, c->simple) == 0 && self) {
                    const char* other = NULL;
                    bool amb = false;
                    const char* got = svVisibleAfter(x, c, repl, useNs, x->usings, &other, &amb);
                    if (amb) svMoveConflict(c, path, tk->line, fcFmt(t, "after the move '%s' would be ambiguous (E4062): '%s' and '%s' are both visible", repl, got, other));
                    else if (got && strcmp(got, c->newKey) != 0) svMoveConflict(c, path, tk->line, fcFmt(t, "after the move '%s' would mean '%s' instead of '%s'", repl, got, c->newKey));
                }
            }
            if (strcmp(repl, written) == 0) { i = kTok; continue; }
            if (strcmp(repl, c->key) == 0 && strcmp(c->key, c->newKey) == 0) { i = kTok; continue; }
            if (gTok >= 0) { off = gOff; tk = SVT(x, gTok); }
            svAddEdit(t, inside && !c->inPlace ? inSlice : mine, path, off, endOff - off, tk->line, tk->column, repl, NULL);
            i = kTok;
        }
    }
    if (isDecl) {
        FcJson* nss = fcJsonGet(df.item, "namespaces");
        int nns = nss && nss->items ? nss->items->count : 0;
        int declEnd = svJInt(df.item, "end");
        bool inPlace = df.count == 1 && nns == 1 && c->newNs[0];
        c->inPlace = inPlace;
        if (inPlace) {
            FcJson* ns0 = (FcJson*)nss->items->items[0];
            int a = svJInt(ns0, "start") + 9, bEnd = svJInt(ns0, "open"), line, col;
            while (a < bEnd && (s[a] == ' ' || s[a] == '\t')) a++;
            while (bEnd > a && (s[bEnd - 1] == ' ' || s[bEnd - 1] == '\t' || s[bEnd - 1] == '\r' || s[bEnd - 1] == '\n')) bEnd--;
            svLineColumn(s, len, a, &line, &col);
            svAddEdit(t, mine, path, a, bEnd - a, line, col, c->newNs, NULL);
        } else {
            /* cut: the slice and the namespace blocks that stay empty; the slice (with its edits) goes to the end of the file */
            SvCut cuts[48];
            int ncut = 0, nn, line, col;
            FcBuf sb = {0};
            int pos = sliceStart;
            const char* eol = "\n";
            const char* body;
            FcBuf add = {0};
            for (i = 0; i < len; i++) if (s[i] == '\n') { if (i > 0 && s[i - 1] == '\r') eol = "\r\n"; break; }
            svCutAdd(cuts, &ncut, sliceStart, sliceEnd);
            for (nn = nns - 1; nn >= 0; nn--) {
                FcJson* b0 = (FcJson*)nss->items->items[nn];
                int open = svJInt(b0, "open"), close = svJInt(b0, "close"), hs = svJInt(b0, "start"), he;
                if (ncut >= 46 || !svBlankIn(s, open + 1, close, cuts, ncut)) break;
                { int ls = svLineStartAt(s, hs); if (svBlankRange(s, ls, hs)) hs = ls; }
                he = svAfterLine(s, len, close + 1);
                svCutAdd(cuts, &ncut, hs, he);
            }
            fcBufStr(&sb, "");
            for (i = 0; i < inSlice->count; i++) {
                const SvEdit* ed = (const SvEdit*)inSlice->items[i];
                fcBufStr(&sb, fc8FromU16(t, s + pos, ed->offset - pos));
                fcBufStr(&sb, ed->newText);
                pos = ed->offset + ed->length;
            }
            fcBufStr(&sb, fc8FromU16(t, s + pos, sliceEnd - pos));
            body = fcBufDone(t, &sb);
            fcBufStr(&add, "");
            if (len > 0 && s[len - 1] != '\n') fcBufStr(&add, eol);
            if (len > 0) fcBufStr(&add, eol);
            if (c->newNs[0]) {
                fcBufFmt(&add, "namespace %s {%s", c->newNs, eol);
                fcBufStr(&add, svReindent(t, body, eol, 4));
                { const char* bp = add.p; size_t bl = strlen(bp); if (!(bl >= 1 && bp[bl - 1] == '\n')) fcBufStr(&add, eol); }
                fcBufStr(&add, "}");
                fcBufStr(&add, eol);
            } else {
                fcBufStr(&add, svReindent(t, body, eol, 0));
                { const char* bp = add.p; size_t bl = strlen(bp); if (!(bl >= 1 && bp[bl - 1] == '\n')) fcBufStr(&add, eol); }
            }
            /* the cuts in order, then the insertion */
            for (nn = 0; nn < ncut; nn++) {
                int lo = nn, k2;
                for (k2 = nn + 1; k2 < ncut; k2++) if (cuts[k2].a < cuts[lo].a) lo = k2;
                { SvCut tmp = cuts[nn]; cuts[nn] = cuts[lo]; cuts[lo] = tmp; }
            }
            {   /* the edits of the places that are not inside a cut come in the order of the file */
                int mi = 0;
                FcList* merged = fcListNew(t);
                for (nn = 0; nn < ncut; nn++) {
                    while (mi < mine->count && ((const SvEdit*)mine->items[mi])->offset < cuts[nn].a) fcListAdd(t, merged, mine->items[mi++]);
                    svLineColumn(s, len, cuts[nn].a, &line, &col);
                    svAddEdit(t, merged, path, cuts[nn].a, cuts[nn].b - cuts[nn].a, line, col, "", NULL);
                }
                while (mi < mine->count) fcListAdd(t, merged, mine->items[mi++]);
                svLineColumn(s, len, len, &line, &col);
                svAddEdit(t, merged, path, len, 0, line, col, fcBufDone(t, &add), NULL);
                mine = merged;
            }
            (void)declEnd;
        }
    }
    for (i = 0; i < mine->count; i++) { fcListAdd(t, c->edits, mine->items[i]); n++; }
    return n;
}

static void svMove(SvServer* S, SvDoc* d, SvIndex* x, int offset, FcJson* params, FcBuf* b) {
    FcCtx* t = S->lang.tmp;
    const char* newNs = svJStr(params, "namespace");
    int idStart, hintCount = 0, tok;
    const char* name = svReadIdentifierAt(x, offset, &idStart);
    SvResolved* target;
    SvScope sc;
    SvMoveCtx mc;
    SvMkTarget tg;
    FcList* edits = fcListNew(t);
    FcList* hints = fcListNew(t);
    FcList* loose = fcListNew(t);
    const char* problem = NULL;
    const char* why = NULL;
    const char* key;
    tok = name ? svFindTokenIndex(x, idStart) : -1;
    if (tok >= 0 && svNamespaceSegmentAt(x, tok, NULL)) { fcBufStr(b, "null"); return; }
    target = svResolveSymbol(x, offset);
    if (!target || !name || target->include || target->localTok >= 0 || target->member || target->enumMember || target->text || (!target->cls && !target->enumKey)
        || (target->cls && target->cls->isGenerated) || (!target->prelude && target->line <= 0)) {
        fcBufStr(b, "null");
        return;
    }
    key = target->cls ? target->cls->name : target->enumKey;
    memset(&mc, 0, sizeof mc);
    mc.key = key;
    mc.simple = strrchr(key, '.') ? strrchr(key, '.') + 1 : key;
    mc.oldNs = svNsOfKey(t, key);
    mc.newNs = newNs;
    mc.newKey = newNs[0] ? fcFmt(t, "%s.%s", newNs, mc.simple) : mc.simple;
    mc.declPath = target->file ? target->file : d->path;
    mc.edits = edits;
    mc.t = t;
    svScopeOpen(S, d, params, &sc);
    problem = svRenameRefusal(S, d, x, target, name, &sc);
    if (!problem && strcmp(mc.oldNs, newNs) == 0) problem = fcFmt(t, "'%s' is in the namespace '%s' already", mc.simple, newNs);
    if (!problem && svTypeKeyExists(x, mc.newKey)) why = fcFmt(t, "'%s' already exists", mc.newKey);
    if (!problem && !why && svDictKey(&x->namespaces, mc.newKey)) why = fcFmt(t, "'%s' already is a namespace", mc.newKey);
    if (!problem && !why) {
        svScanScope(S, d, x, target, mc.simple, &sc, svMoveFn, &mc);
        if (!mc.declSeen && !mc.problem) mc.problem = "the declaration is not in a file of the scope";
        if (mc.problem) problem = mc.problem;
        if (!problem && mc.conflict) why = mc.conflict;
    }
    if (!problem && !why) {
        memset(&tg, 0, sizeof tg);
        tg.x = x; tg.name = mc.simple; tg.what = 2; tg.full = key; tg.moveKey = mc.newKey;
        hintCount = svMarkupAndHints(S, &sc, &tg, mc.simple, edits, hints);
        if (sc.kind == SV_SCOPE_PATH) svLooseCandidates(S, &sc, mc.simple, loose);
    }
    fcBufStr(b, "{\"name\":");
    svJsonEsc(b, mc.simple);
    fcBufStr(b, ",\"from\":");
    svJsonEsc(b, mc.oldNs);
    fcBufStr(b, ",\"to\":");
    svJsonEsc(b, newNs);
    fcBufStr(b, ",\"newKey\":");
    svJsonEsc(b, mc.newKey);
    fcBufChar(b, ',');
    svTargetJson(S, d, target, b);
    fcBufFmt(b, ",\"kind\":\"%s\"", mc.kind ? mc.kind : target->cls ? "class" : "enum");
    if (problem || why) { fcBufStr(b, ",\"count\":0,\"edits\":[]"); edits->count = 0; hints->count = 0; loose->count = 0; hintCount = 0; }
    else { fcBufFmt(b, ",\"count\":%d,\"edits\":", edits->count); svEditsJson(b, edits); }
    if (problem) { fcBufStr(b, ",\"refused\":"); svJsonEsc(b, problem); }
    if (why) { fcBufStr(b, ",\"conflict\":"); svJsonEsc(b, why); }
    svRefactorExtras(S, b, &sc, edits, hints, hintCount, loose);
    fcBufChar(b, '}');
    svScopeClose(&sc);
}
