/* native/forge/tools/trust.c - which scripts of a project may run (docs/tools/automation.md, docs/spec/AUTOMATION.md section 4): what a solution's scripts need
 * beyond their frame, the hash of the scripts, and trust.json beside toolchain.json - what the user of this machine has confirmed. `forge trust`.
 *
 * Nothing here can be decided by the project: where it says it comes from (settings.author, .git/config) is text. A project is `own` (made here with `forge new`,
 * or named so with `forge trust --own`), `known` (cloned by spark from an owner the user marked) or `unknown`. */

/* a project or the solution with its scripts */
typedef struct AuOwner {
    PjLoaded* project;             /* NULL: the solution */
    const char* name; const char* directory; const char* file; const char* rel /* of the file, from the root */;
    const PjAutomation* block;
    PjScripts s;
    FcList* files;                 /* the sources of the scripts, the libraries they use and what these include or embed (full paths) */
} AuOwner;
/* something the scripts want that the frame does not allow */
typedef struct AuNeed {
    const char* owner; const char* kind; const char* value; const char* why; const char* resolved /* the program that starts (`run`) */; const char* risk; const char* toolchain /* the one the command or the arguments belong to */;
    FcList* files;                 /* those of the solution it starts or loads (full paths; one may not be there): their content belongs to the hash, no script writes to them */
} AuNeed;
static const char* auReal(FcCtx* c, const char* full);   /* (tools/automation.c) */
static bool auBelow(FcCtx* c, const char* path, const char* folder);

/* ---- the scripts of a workspace ---- */
static bool auIsSimulation(FcCtx* c, const char* file) { const char* e = pjExtension(c, file); return pjIEq(e, ".biscuit") || pjIEq(e, ".fsim"); }
static void auVisit(PjWorkspace* w, PjLoaded* p, FcList* visited, FcList* order) {
    FcList* refs;
    int i;
    if (pjInList(visited, p) || visited->count > 4096) return;
    fcListAdd(w->c, visited, p);
    refs = pjReferencedProjects(w, p);
    for (i = 0; i < refs->count; i++) auVisit(w, (PjLoaded*)refs->items[i], visited, order);
    fcListAdd(w->c, order, p);
}
/* the project and all it refers to, those first, into `out` */
static void auClosure(PjWorkspace* w, PjLoaded* p, FcList* out) { auVisit(w, p, fcListCopy(w->c, out), out); }
/* the text of a file of a script (of the editor, `--overlay`), as UTF-8 with the line ends of Unix: the hash is the same on every system. NULL: not there */
static uint8_t* auFileBytes(FcCtx* c, const TcOptions* o, const char* path, size_t* n) {
    const char* text = o && o->overlays->count > 0 ? tcTextOf(c, o, path) : NULL;
    uint8_t* bytes;
    size_t i, k = 0;
    if (text) {
        FcBuf b = {0};
        fcBufStr(&b, "");
        fcOut8(&b, text);
        bytes = (uint8_t*)b.p; *n = b.len;
    } else bytes = fbReadFile(path, n);
    if (!bytes || memchr(bytes, 0, *n)) return bytes;
    for (i = 0; i < *n; i++) if (!(bytes[i] == '\r' && i + 1 < *n && bytes[i + 1] == '\n')) bytes[k++] = bytes[i];
    *n = k;
    return bytes;
}
typedef struct AuDeps { FcCtx* c; FcList* files; const char* folder; } AuDeps;
static const char* auDepFile(void* state, const char* written) {
    AuDeps* d = (AuDeps*)state;
    const char* full = pjFull(d->c, pjReplaceChar(d->c, written, '\\', '/'), d->folder);
    if (nbFileExists(full) && !fcListHasStr(d->files, full)) fcListAdd(d->c, d->files, (void*)full);
    return written;
}
/* the files that `files` include (`#include "x"`) and embed (`new Resource("x")`), theirs too: they are part of the script as much as it is */
static void auDependencies(FcCtx* c, const TcOptions* o, FcList* files) {
    AuDeps d;
    int i, k;
    d.c = c; d.files = files;
    for (i = 0; i < files->count && files->count < 20000; i++) {
        const char* path = (const char*)files->items[i];
        const char* ext = pjExtension(c, path);
        size_t n = 0;
        uint8_t* bytes;
        FcList* lines;
        if (!pjIEq(ext, ".fire") && !pjIEq(ext, ".fi") && !pjIEq(ext, ".fic") && !pjIEq(ext, ".script")) continue;
        bytes = auFileBytes(c, o, path, &n);
        if (!bytes) continue;
        d.folder = fcDirectoryName(c, path);
        lines = fgSplit(c, fcStrN(c, (const char*)bytes, n), '\n');
        free(bytes);
        for (k = 0; k < lines->count; k++) {
            const char* line = (const char*)lines->items[k];
            const char* arg;
            size_t len;
            if (pjLineDirective(line, "include", &arg, &len)) auDepFile(&d, fcStrN(c, arg, len));
            else if (strstr(line, "Resource")) pjMapResourcePaths(c, line, auDepFile, &d);
        }
    }
}
static AuOwner* auOwnerNew(FcCtx* c, const TcOptions* o, PjWorkspace* w, PjLoaded* p, const char* root) {
    AuOwner* a = (AuOwner*)fcAlloc(c, sizeof *a);
    FcList* items;
    int i, k;
    a->project = p;
    a->name = p ? p->project->name : w->solution->name;
    a->directory = p ? p->project->directory : w->solution->directory;
    a->file = p ? p->project->filePath : w->solution->filePath;
    a->rel = pjRelative(c, root, a->file);
    a->block = p ? p->project->automation : w->solution->automation;
    items = p ? p->items : pjSolutionItems(w, NULL, NULL);
    a->s = pjScriptsOf(c, a->directory, a->block, items);
    a->files = fcListNew(c);
    if (!a->s.build && !a->s.publish) return a;
    for (i = 0; i < a->s.files->count; i++) if (!auIsSimulation(c, (const char*)a->s.files->items[i])) fcListAdd(c, a->files, a->s.files->items[i]);
    if (a->s.build && !fcListHasStr(a->files, a->s.build)) fcListAdd(c, a->files, (void*)a->s.build);
    if (a->s.publish && !fcListHasStr(a->files, a->s.publish)) fcListAdd(c, a->files, (void*)a->s.publish);
    if (a->block) {
        FcList* libraries = fcListNew(c);
        for (i = 0; i < a->block->references->count; i++) {
            const PjReference* r = (const PjReference*)a->block->references->items[i];
            const char* path;
            if (!pjRefIsProject(r)) continue;
            path = pjFull(c, pjReplaceChar(c, r->project, '\\', '/'), a->directory);
            if (!nbFileExists(path)) { fcListAdd(c, a->s.problems, (void*)fcFmt(c, "automation.references: the project '%s' does not exist.", r->project)); continue; }
            FC_TRY(c) {
                auClosure(w, pjLoadProject(w, path, false), libraries);
            } FC_CATCH(c) {
                if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
                fcListAdd(c, a->s.problems, (void*)c->err.message);
            } FC_END_TRY;
        }
        for (i = 0; i < libraries->count; i++) {
            const PjLoaded* l = (const PjLoaded*)libraries->items[i];
            if (!fcListHasStr(a->files, l->project->filePath)) fcListAdd(c, a->files, (void*)l->project->filePath);
            for (k = 0; k < l->items->count; k++) {
                const PjItem* it = (const PjItem*)l->items->items[k];
                const char* full;
                if (it->action != PJ_ACT_BUILD && it->action != PJ_ACT_NATIVE) continue;
                full = pjFull(c, it->path, l->project->directory);
                if (!fcListHasStr(a->files, full)) fcListAdd(c, a->files, (void*)full);
            }
        }
    }
    auDependencies(c, o, a->files);
    return a;
}
static int auCmpOwner(const void* a, const void* b) { return strcmp((*(const AuOwner* const*)a)->rel, (*(const AuOwner* const*)b)->rel); }
/* the solution and every project of the workspace, those only referenced too, by their path */
static FcList* auOwners(FcCtx* c, const TcOptions* o, PjWorkspace* w, const char* root) {
    FcList* projects = fcListNew(c);
    FcList* r = fcListNew(c);
    int i;
    for (i = 0; i < w->members->count; i++) auClosure(w, (PjLoaded*)w->members->items[i], projects);
    for (i = 0; i < projects->count; i++) fcListAdd(c, r, auOwnerNew(c, o, w, (PjLoaded*)projects->items[i], root));
    if (r->count > 1) qsort(r->items, (size_t)r->count, sizeof(void*), auCmpOwner);
    if (w->solution) fcListInsert(c, r, 0, auOwnerNew(c, o, w, NULL, root));
    return r;
}
static bool auHasScript(const AuOwner* a) { return a->s.build || a->s.publish; }

/* ---- what they need ---- */
/* the program a name of `run` starts: a path from the folder of the file that names it, else the first on the PATH; NULL: none */
static const char* auProgram(FcCtx* c, const char* directory, const char* name) {
#ifdef _WIN32
    static const char* const ends[] = { "", ".exe", ".com", NULL };   /* (.bat and .cmd are for cmd.exe: list that) */
    const char separator = ';';
#else
    static const char* const ends[] = { "", NULL };
    const char separator = ':';
#endif
    const char* n = pjReplaceChar(c, name, '\\', '/');
    const char* path = getenv("PATH");
    const char* home = getenv("HOME");
    FcList* dirs;
    int i, k;
    if (n[0] == '~' && n[1] == '/' && home) n = nbCombine(c, home, n + 2);
    if (strchr(n, '/')) {
        for (k = 0; ends[k]; k++) { const char* f = pjFull(c, fcFmt(c, "%s%s", n, ends[k]), directory); if (nbFileExists(f)) return f; }
        return NULL;
    }
    dirs = fgSplit(c, path ? pjReplaceChar(c, path, '\\', '/') : "", separator);
    for (i = 0; i < dirs->count; i++) {
        const char* d = (const char*)dirs->items[i];
        if (!nbIsRooted(d)) continue;   /* (an empty or relative entry is the current folder: a program of the project) */
        for (k = 0; ends[k]; k++) {
            const char* f = nbCombine(c, d, fcFmt(c, "%s%s", n, ends[k]));
            if (nbFileExists(f) && access(f, X_OK) == 0) return pjFull(c, f, ".");
        }
    }
    return NULL;
}
/* a word for a program that takes any command, or one that lies in the project (NULL: a program like others) */
static const char* auRisk(FcCtx* c, const char* root, const char* program) {
    static const char* const shells[] = { "sh", "bash", "dash", "zsh", "ksh", "fish", "csh", "tcsh", "busybox", "env", "xargs", "cmd", "powershell", "pwsh", "cscript", "wscript", "mshta", "rundll32",
        "python", "perl", "ruby", "node", "deno", "bun", "php", "lua", "tclsh", "awk", "gawk", "make", "cmake", "git", "ssh", "npm", "npx", "dotnet", "java", "fire", "forge", NULL };
    const char* stem;
    size_t n;
    int i;
    if (!program) return NULL;
    if (fcStartsWith(program, fcFmt(c, "%s/", root))) return "it is a file of this project";
    stem = pjLower(c, pjStem(c, program));
    for (n = strlen(stem); n > 0 && (isdigit((unsigned char)stem[n - 1]) || stem[n - 1] == '.'); n--) { }   /* (python3.12) */
    for (i = 0; shells[i]; i++) if (strlen(shells[i]) == n && memcmp(shells[i], stem, n) == 0) return "it runs any command it is given";
    return NULL;
}
static const char* auNeedPath(FcCtx* c, const char* directory, const char* value) {
    const char* v = pjReplaceChar(c, value, '\\', '/');
    const char* home = getenv("HOME");
#ifdef _WIN32
    if (!home || !*home) home = getenv("USERPROFILE");
#endif
    if (streq0(v, "~")) return home && *home ? pjFull(c, home, ".") : NULL;
    if (fcStartsWith(v, "~/")) return home && *home ? pjTrimEndSep(c, pjFull(c, v + 2, home)) : NULL;
    return pjTrimEndSep(c, pjFull(c, v, directory));
}
/* a file a need names, when it lies in the solution (also by way of a link) */
static void auNeedFile(FcCtx* c, AuNeed* x, const char* root, const char* path) {
    const char* real;
    if (!path || (x->files && fcListHasStr(x->files, path))) return;
    if (!auBelow(c, path, root) && ((real = auReal(c, path)) == NULL || !auBelow(c, real, auReal(c, root)))) return;
    if (!x->files) x->files = fcListNew(c);
    fcListAdd(c, x->files, (void*)path);
}
/* `native` names a file (else a package or an import) */
static bool auIsLibraryFile(FcCtx* c, const char* value) { const char* e = pjExtension(c, value); return strpbrk(value, "/\\") || pjIEq(e, ".so") || pjIEq(e, ".dll") || pjIEq(e, ".dylib"); }
/* a path in `run` or `native`; what Windows would start for it too, so that the hash is the same on every system */
static void auNeedFiles(FcCtx* c, AuNeed* x, const char* root, const char* path) {
    auNeedFile(c, x, root, path);
    if (path && nbFileExists(fcFmt(c, "%s.exe", path))) auNeedFile(c, x, root, fcFmt(c, "%s.exe", path));
    if (path && nbFileExists(fcFmt(c, "%s.com", path))) auNeedFile(c, x, root, fcFmt(c, "%s.com", path));
}
/* a folder of programs: itself (nothing new comes into it) and what is in it */
static void auProgramFolder(FcCtx* c, AuNeed* x, const char* root, const char* folder) {
    FcList* names;
    int i;
    if (!nbDirExists(folder) || streq0(pjTrimEndSep(c, folder), root) || !auBelow(c, folder, root) || (x->files && fcListHasStr(x->files, folder))) return;
    auNeedFile(c, x, root, folder);
    names = fcListNew(c);
    pjEnumerate(c, folder, names, NULL);
    if (names->count > 1) qsort(names->items, (size_t)names->count, sizeof(void*), fcCmpOrdinal);
    for (i = 0; i < names->count; i++) auNeedFile(c, x, root, nbCombine(c, folder, (const char*)names->items[i]));
}
/* the words of a command that name a file, from any folder it may run in */
static void auCommandFiles(FcCtx* c, AuNeed* x, const FcList* owners, const char* root, const char* configFolder, const char* command) {
    const char* p = command;
    bool programs = false;   /* (behind -B: the folder gcc takes its own programs from) */
    while (*p) {
        FcBuf b = {0};
        char quote = 0;
        const char* word;
        const char* part;
        int i;
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) break;
        fcBufStr(&b, "");
        for (; *p && (quote || !isspace((unsigned char)*p)); p++) {
            if (quote ? *p == quote : *p == '"' || *p == '\'') { quote = quote ? 0 : *p; continue; }
            fcBufChar(&b, *p == '\\' ? '/' : *p);
        }
        word = fcBufDone(c, &b);
        if (streq0(word, "-B")) { programs = true; continue; }
        if (programs || (word[0] == '-' && word[1] == 'B' && word[2])) {
            const char* folder = programs ? word : word + 2;
            auProgramFolder(c, x, root, pjFull(c, folder, configFolder));
            auProgramFolder(c, x, root, pjFull(c, folder, root));
            for (i = 0; i < owners->count; i++) auProgramFolder(c, x, root, pjFull(c, folder, ((const AuOwner*)owners->items[i])->directory));
            programs = false;
        }
        for (part = word; part && *part; part = strchr(part, '='), part = part ? part + 1 : NULL) {
            const char* f;
            /* (`@file`, and a folder or file right behind a short option: -Btools, -Ltools) */
            if (*part == '@' && part[1]) part++;
            else if (part == word && part[0] == '-' && isalpha((unsigned char)part[1]) && part[2] && strchr("BILl", part[1])) part += 2;
            f = pjFull(c, part, configFolder);
            if (nbFileExists(f)) auNeedFile(c, x, root, f);
            f = pjFull(c, part, root);
            if (nbFileExists(f)) auNeedFile(c, x, root, f);
            for (i = 0; i < owners->count; i++) { f = pjFull(c, part, ((const AuOwner*)owners->items[i])->directory); if (nbFileExists(f)) auNeedFile(c, x, root, f); }
        }
    }
}
/* everything the scripts of the workspace ask for; the commands of fire.native.json in it too: a toolchain of the project is a program forge starts for it */
static FcList* auNeeds(FcCtx* c, const FcList* owners, const char* root) {
    FcList* r = fcListNew(c);
    FcList* configs = fcListNew(c);
    int i, k;
    for (i = 0; i < owners->count; i++) {
        const AuOwner* a = (const AuOwner*)owners->items[i];
        if (!auHasScript(a) || !a->block) continue;
        for (k = 0; k < a->block->needs->count; k++) {
            const PjNeed* n = (const PjNeed*)a->block->needs->items[k];
            AuNeed* x = (AuNeed*)fcAlloc(c, sizeof *x);
            x->owner = a->rel; x->kind = n->kind; x->value = n->value; x->why = n->why;
            if (streq0(n->kind, "run")) { x->resolved = auProgram(c, a->directory, n->value); x->risk = auRisk(c, root, x->resolved); auNeedFile(c, x, root, x->resolved); }
            else if (streq0(n->kind, "write") || streq0(n->kind, "read")) x->resolved = auNeedPath(c, a->directory, n->value);
            if ((streq0(n->kind, "run") && strpbrk(n->value, "/\\")) || (streq0(n->kind, "native") && auIsLibraryFile(c, n->value))) auNeedFiles(c, x, root, auNeedPath(c, a->directory, n->value));
            fcListAdd(c, r, x);
        }
    }
    for (i = 0; i < owners->count; i++) {
        const AuOwner* a = (const AuOwner*)owners->items[i];
        NbConfig* volatile config = NULL;
        FC_TRY(c) {
            config = nbConfigFindFor(c, a->file);
        } FC_CATCH(c) {
            if (c->err.kind != FC_ERR_INTERNAL && c->err.kind != FC_ERR_PROJECT) fcRethrow(c);   /* (the build says what is wrong with it) */
        } FC_END_TRY;
        if (!config || !config->path || fcListHasStr(configs, pjFull(c, config->path, "."))) continue;
        fcListAdd(c, configs, (void*)pjFull(c, config->path, "."));
        if (!fcStartsWith((const char*)configs->items[configs->count - 1], fcFmt(c, "%s/", root))) continue;   /* (one above the solution is the user's) */
        for (k = 0; k < config->toolchains->count; k++) {
            const NbToolchain* t = (const NbToolchain*)config->toolchains->items[k];
            const char* commands[4];
            const FcList* more[2];
            FcBuf words = {0};
            int m, q;
            commands[0] = t->command; commands[1] = t->buildCommand; commands[2] = t->compiler; commands[3] = t->ccompiler;
            for (m = 0; m < 4; m++) {
                AuNeed* x;
                if (!commands[m] || !*commands[m] || (m >= 2 && !strpbrk(commands[m], "/\\"))) continue;   /* (a compiler by its name is the one of the machine) */
                x = (AuNeed*)fcAlloc(c, sizeof *x);
                x->owner = pjRelative(c, root, (const char*)configs->items[configs->count - 1]);
                x->kind = "toolchain";
                x->value = pjPrintable(c, commands[m]);
                x->toolchain = pjPrintable(c, (const char*)config->toolchainNames->items[k]);
                x->why = fcFmt(c, "the toolchain %s of %s", x->toolchain, x->owner);
                auNeedFile(c, x, root, (const char*)configs->items[configs->count - 1]);
                auCommandFiles(c, x, owners, root, fcDirectoryName(c, (const char*)configs->items[configs->count - 1]), commands[m]);
                fcListAdd(c, r, x);
            }
            /* what every call of the compiler gets as it is written: `-B ./tools`, `-fplugin=x.so`, `@file` make it start or load something else */
            more[0] = t->args; more[1] = t->libs;
            fcBufStr(&words, "");
            for (m = 0; m < 2; m++) for (q = 0; more[m] && q < more[m]->count; q++) fcBufFmt(&words, strchr((const char*)more[m]->items[q], ' ') ? "%s\"%s\"" : "%s%s", words.len ? " " : "", (const char*)more[m]->items[q]);
            if (words.len) {
                const char* name = (const char*)config->toolchainNames->items[k];
                AuNeed* x = (AuNeed*)fcAlloc(c, sizeof *x);
                x->owner = pjRelative(c, root, (const char*)configs->items[configs->count - 1]);
                x->kind = "arguments";
                x->value = pjPrintable(c, words.p);
                x->toolchain = pjPrintable(c, name);
                x->why = fcFmt(c, "the toolchain %s of %s", x->toolchain, x->owner);
                auNeedFile(c, x, root, (const char*)configs->items[configs->count - 1]);
                auCommandFiles(c, x, owners, root, fcDirectoryName(c, (const char*)configs->items[configs->count - 1]), words.p);
                fcListAdd(c, r, x);
            }
            fcBufFree(&words);
        }
    }
    return r;
}
/* the hash of the scripts and of what they need: paths relative to the solution, the texts without \r - the same in every copy, on every system */
static const char* auHash(FcCtx* c, const TcOptions* o, const FcList* owners, const FcList* needs, const char* root) {
    FcSha256 h;
    int i, k;
    fcShaInit(&h);
    pjHashAdd(c, &h, "fire scripts 1");
    for (i = 0; i < owners->count; i++) {
        const AuOwner* a = (const AuOwner*)owners->items[i];
        FcList* names;
        if (!auHasScript(a)) continue;
        pjHashAdd(c, &h, "owner"); pjHashAdd(c, &h, a->rel);
        pjHashAdd(c, &h, a->s.build ? pjRelative(c, root, a->s.build) : ""); pjHashAdd(c, &h, a->s.publish ? pjRelative(c, root, a->s.publish) : "");
        for (k = 0; a->block && k < a->block->references->count; k++) {
            const PjReference* r = (const PjReference*)a->block->references->items[k];
            pjHashAdd(c, &h, fcFmt(c, "reference %s %s", r->project ? pjReplaceChar(c, r->project, '\\', '/') : r->package ? r->package : "", r->version ? r->version : ""));
        }
        names = fcListNew(c);
        for (k = 0; k < a->files->count; k++) fcListAdd(c, names, (void*)pjRelative(c, root, (const char*)a->files->items[k]));
        if (names->count > 1) qsort(names->items, (size_t)names->count, sizeof(void*), fcCmpOrdinal);
        for (k = 0; k < names->count; k++) {
            size_t n = 0;
            uint8_t* bytes = auFileBytes(c, o, pjFull(c, (const char*)names->items[k], root), &n);
            FcSha256 one;
            fcShaInit(&one);
            if (bytes && n) fcShaUpdate(&one, bytes, n);
            free(bytes);
            pjHashAdd(c, &h, "file"); pjHashAdd(c, &h, (const char*)names->items[k]); pjHashAdd(c, &h, fcShaHex(c, &one));
        }
    }
    for (i = 0; i < needs->count; i++) {
        const AuNeed* n = (const AuNeed*)needs->items[i];
        pjHashAdd(c, &h, "need"); pjHashAdd(c, &h, n->owner); pjHashAdd(c, &h, n->kind); pjHashAdd(c, &h, n->value);
        for (k = 0; n->files && k < n->files->count; k++) {
            const char* path = (const char*)n->files->items[k];
            const char* real = auBelow(c, path, root) ? NULL : auReal(c, path);
            size_t size = 0;
            uint8_t* bytes = auFileBytes(c, NULL, path, &size);   /* (what starts is the file, not a text of the editor) */
            FcSha256 one;
            fcShaInit(&one);
            if (bytes && size) fcShaUpdate(&one, bytes, size);
            pjHashAdd(c, &h, "program"); pjHashAdd(c, &h, real ? pjRelative(c, auReal(c, root), real) : pjRelative(c, root, path)); pjHashAdd(c, &h, bytes ? fcShaHex(c, &one) : "-");
            free(bytes);
        }
    }
    return fcStrN(c, fcShaHex(c, &h), 32);
}

/* ---- trust.json ---- */
typedef struct AuClone { const char* folder; const char* origin; } AuClone;   /* a repository that a tool cloned: every project in it comes from there */
typedef struct AuTrusted { const char* file; const char* level /* own, known, unknown */; const char* origin; bool warned; const char* hash; FcList* needs /* AuNeed* */; FcList* secrets /* the names of those kept for it: tools/secrets.c */; } AuTrusted;
typedef struct AuTrust { FcList* publishers; FcList* clones; FcList* projects; } AuTrust;
static const char* auTrustFile(FcCtx* c) { const char* d = nbUserConfigDir(c); return d ? nbCombine(c, d, "trust.json") : NULL; }
static const char* auText(const FjValue* v, const char* name) { const FjValue* x = fjProp(v, name); return x && x->kind == FJK_STRING ? x->text : NULL; }
static AuTrust* auTrustLoad(FcCtx* c) {
    AuTrust* t = (AuTrust*)fcAlloc(c, sizeof *t);
    const char* file = auTrustFile(c);
    size_t n = 0;
    uint8_t* bytes = file ? fbReadFile(file, &n) : NULL;
    FjError error;
    const FjValue* v;
    const FjValue* l;
    int i, k;
    t->publishers = fcListNew(c);
    t->clones = fcListNew(c);
    t->projects = fcListNew(c);
    if (!bytes) return t;
    v = fjParseStrict(c, bytes, n, &error);
    if (!v || v->kind != FJK_OBJECT) return t;   /* (unreadable: nothing is trusted) */
    l = fjProp(v, "publishers");
    for (i = 0; l && l->kind == FJK_ARRAY && i < l->items->count; i++) if (((const FjValue*)l->items->items[i])->kind == FJK_STRING) fcListAdd(c, t->publishers, (void*)((const FjValue*)l->items->items[i])->text);
    l = fjProp(v, "clones");
    for (i = 0; l && l->kind == FJK_ARRAY && i < l->items->count; i++) {
        const FjValue* e = (const FjValue*)l->items->items[i];
        AuClone* x;
        if (e->kind != FJK_OBJECT || !auText(e, "folder") || !auText(e, "origin")) continue;
        x = (AuClone*)fcAlloc(c, sizeof *x);
        x->folder = auText(e, "folder"); x->origin = auText(e, "origin");
        fcListAdd(c, t->clones, x);
    }
    l = fjProp(v, "projects");
    for (i = 0; l && l->kind == FJK_ARRAY && i < l->items->count; i++) {
        const FjValue* e = (const FjValue*)l->items->items[i];
        const FjValue* needs;
        const FjValue* w;
        AuTrusted* p;
        if (e->kind != FJK_OBJECT || !auText(e, "file")) continue;
        p = (AuTrusted*)fcAlloc(c, sizeof *p);
        p->file = auText(e, "file"); p->level = auText(e, "level"); p->origin = auText(e, "origin"); p->hash = auText(e, "hash");
        if (!p->level) p->level = "unknown";
        w = fjProp(e, "warned");
        p->warned = w && w->kind == FJK_TRUE;
        p->needs = fcListNew(c);
        needs = fjProp(e, "needs");
        for (k = 0; needs && needs->kind == FJK_ARRAY && k < needs->items->count; k++) {
            const FjValue* x = (const FjValue*)needs->items->items[k];
            AuNeed* a = (AuNeed*)fcAlloc(c, sizeof *a);
            if (x->kind != FJK_OBJECT) continue;
            a->owner = auText(x, "project"); a->kind = auText(x, "kind"); a->value = auText(x, "name"); a->resolved = auText(x, "path");
            if (a->owner && a->kind && a->value) fcListAdd(c, p->needs, a);
        }
        p->secrets = fcListNew(c);
        needs = fjProp(e, "secrets");
        for (k = 0; needs && needs->kind == FJK_ARRAY && k < needs->items->count; k++) if (((const FjValue*)needs->items->items[k])->kind == FJK_STRING) fcListAdd(c, p->secrets, (void*)((const FjValue*)needs->items->items[k])->text);
        fcListAdd(c, t->projects, p);
    }
    return t;
}
static const char* auOriginOf(FcCtx* c, const AuTrust* t, const char* file, const AuTrusted* p);
static const char* auPublisherOf(FcCtx* c, const char* address);
static const char* auLevelOf(FcCtx* c, const AuTrust* t, const char* file, const AuTrusted* p);
static const char* auNeedText(FcCtx* c, const AuNeed* n);
/* trust.json; `list`: for a program that shows it (`forge trust --json`) - the level that counts now, whether the file is still there, the sentence of each entry */
static void auTrustJson(FcCtx* c, const AuTrust* t, bool list, FcBuf* out) {
    PkW w;
    int i, k;
    memset(&w, 0, sizeof w);
    fcBufStr(&w.b, "");
    pkWStart(&w, '{');
    pkWName(&w, "format"); pkWInt(&w, 1);
    pkWName(&w, "publishers"); pkWStrList(&w, t->publishers);
    pkWName(&w, "clones");
    pkWStart(&w, '[');
    for (i = 0; i < t->clones->count; i++) {
        const AuClone* x = (const AuClone*)t->clones->items[i];
        pkWStart(&w, '{');
        pkWName(&w, "folder"); pkWStr(&w, x->folder);
        pkWName(&w, "origin"); pkWStr(&w, x->origin);
        pkWEnd(&w, '}');
    }
    pkWEnd(&w, ']');
    pkWName(&w, "projects");
    pkWStart(&w, '[');
    for (i = 0; i < t->projects->count; i++) {
        const AuTrusted* p = (const AuTrusted*)t->projects->items[i];
        pkWStart(&w, '{');
        pkWName(&w, "file"); pkWStr(&w, p->file);
        pkWName(&w, "level"); pkWStr(&w, list ? auLevelOf(c, t, p->file, p) : p->level);
        if (list) {
            const char* origin = auOriginOf(c, t, p->file, p);
            const char* who = origin ? auPublisherOf(c, origin) : NULL;
            if (origin) { pkWName(&w, "origin"); pkWStr(&w, origin); }
            if (who) { pkWName(&w, "publisher"); pkWStr(&w, who); }
            pkWName(&w, "exists"); pkWBool(&w, nbFileExists(p->file));
        } else if (p->origin) { pkWName(&w, "origin"); pkWStr(&w, p->origin); }
        pkWName(&w, "warned"); pkWBool(&w, p->warned);
        if (p->hash) { pkWName(&w, "hash"); pkWStr(&w, p->hash); }
        pkWName(&w, "needs");
        pkWStart(&w, '[');
        for (k = 0; k < p->needs->count; k++) {
            const AuNeed* n = (const AuNeed*)p->needs->items[k];
            pkWStart(&w, '{');
            pkWName(&w, "project"); pkWStr(&w, n->owner);
            pkWName(&w, "kind"); pkWStr(&w, n->kind);
            pkWName(&w, "name"); pkWStr(&w, n->value);
            if (n->resolved) { pkWName(&w, "path"); pkWStr(&w, n->resolved); }
            if (list) { pkWName(&w, "text"); pkWStr(&w, auNeedText(c, n)); }
            pkWEnd(&w, '}');
        }
        pkWEnd(&w, ']');
        if (list || p->secrets->count > 0) { pkWName(&w, "secrets"); pkWStrList(&w, p->secrets); }
        pkWEnd(&w, '}');
    }
    pkWEnd(&w, ']');
    pkWEnd(&w, '}');
    fcBufStr(out, "");
    fcOut8(out, w.b.p);
    fcBufChar(out, '\n');
    fcBufFree(&w.b);
}
static bool auTrustSave(FcCtx* c, const AuTrust* t) {
    const char* file = auTrustFile(c);
    const char* temp;
    FcBuf u = {0};
    bool ok;
    if (!file) return false;
    auTrustJson(c, t, false, &u);
    nbMkdirs(c, fcDirectoryName(c, file));
    temp = fcFmt(c, "%s.%.8s.tmp", file, nbGuid(c));
    ok = nbWriteBytes(c, temp, u.p, u.len) && rename(temp, file) == 0;
    if (!ok) unlink(temp);
    fcBufFree(&u);
    return ok;
}
static bool auSamePath(const char* a, const char* b) {
#if defined(_WIN32) || defined(__APPLE__)
    return pjIEq(a, b);
#else
    return streq0(a, b);
#endif
}
static AuTrusted* auTrustedOf(FcCtx* c, const AuTrust* t, const char* file, bool make) {
    AuTrusted* p;
    int i;
    for (i = 0; i < t->projects->count; i++) if (auSamePath(((AuTrusted*)t->projects->items[i])->file, file)) return (AuTrusted*)t->projects->items[i];
    if (!make) return NULL;
    p = (AuTrusted*)fcAlloc(c, sizeof *p);
    p->file = file; p->level = "unknown"; p->needs = fcListNew(c); p->secrets = fcListNew(c);
    fcListAdd(c, t->projects, p);
    return p;
}
/* `github.com/owner` of the address of a repository (https://, ssh://, git@host:owner/...) or as it was written; NULL: no such thing */
static const char* auPublisherOf(FcCtx* c, const char* address) {
    const char* p = strstr(address, "://");
    const char* at;
    const char* slash;
    const char* end;
    char* r;
    char* q;
    bool scp = !p;
    p = p ? p + 3 : address;
    slash = strchr(p, '/');
    at = strchr(p, '@');
    if (at && (!slash || at < slash)) p = at + 1;
    r = (char*)fcStr(c, p);
    if (scp && (q = strchr(r, ':')) != NULL && (!strchr(r, '/') || q < strchr(r, '/'))) *q = '/';
    slash = strchr(r, '/');
    if (!slash || slash == r || !slash[1] || slash[1] == '/') return NULL;
    end = strchr(slash + 1, '/');
    if ((q = strchr(r, ':')) != NULL && q < slash) { memmove(q, slash, strlen(slash) + 1); slash = q; end = strchr(q + 1, '/'); }   /* (a port) */
    return pjLower(c, end ? fcStrN(c, r, (size_t)(end - r)) : r);
}
/* where a file was cloned from; NULL: nobody has said it */
static const char* auOriginOf(FcCtx* c, const AuTrust* t, const char* file, const AuTrusted* p) {
    const AuClone* best = NULL;
    int i;
    if (p && p->origin) return p->origin;
    for (i = 0; i < t->clones->count; i++) {
        const AuClone* x = (const AuClone*)t->clones->items[i];
        if (auBelow(c, file, x->folder) && (!best || strlen(x->folder) > strlen(best->folder))) best = x;
    }
    return best ? best->origin : NULL;
}
/* the solution of the list that has this project: what was said about it holds for the project built alone, but for what its scripts may do (that is asked per file) */
static const AuTrusted* auSolutionOf(FcCtx* c, const AuTrust* t, const char* file) {
    const AuTrusted* volatile found = NULL;
    volatile int i;
    int k;
    if (!pjIEq(pjExtension(c, file), ".fireproj")) return NULL;
    for (i = 0; i < t->projects->count && !found; i++) {
        const AuTrusted* e = (const AuTrusted*)t->projects->items[i];
        if (!pjIEq(pjExtension(c, e->file), ".firesln") || !auBelow(c, file, pjTrimEndSep(c, fcDirectoryName(c, e->file))) || !nbFileExists(e->file)) continue;
        FC_TRY(c) {
            const PjSolution* s = pjSolutionLoad(c, e->file);
            for (k = 0; k < s->projects->count; k++) if (auSamePath(pjFull(c, pjReplaceChar(c, (const char*)s->projects->items[k], '\\', '/'), s->directory), file)) found = e;
        } FC_CATCH(c) {
            if (c->err.kind != FC_ERR_INTERNAL && c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
        } FC_END_TRY;
    }
    return found;
}
static const char* auLevelOf(FcCtx* c, const AuTrust* t, const char* file, const AuTrusted* p) {
    const AuTrusted* s;
    const char* origin;
    const char* who;
    int i;
    if (p && streq0(p->level, "own")) return "own";
    s = auSolutionOf(c, t, file);
    if (s && streq0(s->level, "own")) return "own";
    origin = auOriginOf(c, t, file, p);
    who = origin ? auPublisherOf(c, origin) : NULL;
    for (i = 0; who && i < t->publishers->count; i++) if (pjIEq((const char*)t->publishers->items[i], who)) return "known";
    return "unknown";
}
/* a new project or solution of this machine (`forge new`) */
static void auTrustOwn(FcCtx* c, const char* file) {
    AuTrust* t = auTrustLoad(c);
    auTrustedOf(c, t, pjFull(c, file, "."), true)->level = "own";
    auTrustSave(c, t);
}

/* does this process have more rights than its user should give a script? */
static bool auElevated(void) {
#ifdef _WIN32
    typedef BOOL (WINAPI* OpenFn)(HANDLE, DWORD, PHANDLE);
    typedef BOOL (WINAPI* InfoFn)(HANDLE, int, LPVOID, DWORD, PDWORD);
    HMODULE lib = LoadLibraryA("advapi32.dll");
    OpenFn openToken = lib ? (OpenFn)(void*)GetProcAddress(lib, "OpenProcessToken") : NULL;
    InfoFn info = lib ? (InfoFn)(void*)GetProcAddress(lib, "GetTokenInformation") : NULL;
    HANDLE token = NULL;
    DWORD elevated = 0, n = 0;
    if (!openToken || !info || !openToken(GetCurrentProcess(), 8 /* TOKEN_QUERY */, &token)) return false;
    if (!info(token, 20 /* TokenElevation */, &elevated, sizeof elevated, &n)) elevated = 0;
    CloseHandle(token);
    return elevated != 0;
#else
    return geteuid() == 0 || getuid() != geteuid();
#endif
}

/* ---- the question ---- */
static bool auSameNeed(const AuNeed* a, const AuNeed* b) {
    return streq0(a->owner, b->owner) && streq0(a->kind, b->kind) && streq0(a->value, b->value) && fcSameText(a->resolved, b->resolved);
}
static const char* auNeedLine(FcCtx* c, const AuNeed* n) {
    const char* why = n->why ? fcFmt(c, " (%s)", n->why) : "";
    const char* path = n->resolved ? n->resolved : n->value;
    if (streq0(n->kind, "write")) return fcFmt(c, "write, delete and read %s%s", path, why);
    if (streq0(n->kind, "read")) return fcFmt(c, "read %s%s", path, why);
    if (streq0(n->kind, "network")) return fcFmt(c, "connect to %s%s", n->value, why);
    if (streq0(n->kind, "environment")) return fcFmt(c, "see the environment variable %s%s", n->value, why);
    if (streq0(n->kind, "secrets")) return fcFmt(c, "read the secret \"%s\" (%s)%s", n->value, pjSecretVariable(c, n->value), why);
    if (streq0(n->kind, "native")) return fcFmt(c, "load the native library of %s%s - it can do all you can", n->value, why);
    if (streq0(n->kind, "arguments")) return fcFmt(c, "give the compiler the arguments %s%s - they can make it start other programs", n->value, why);
    if (streq0(n->kind, "toolchain")) return fcFmt(c, "start the command %s%s - it can do all you can", n->value, why);
    return fcFmt(c, "start the program %s%s%s - it can do all you can%s%s", n->value, n->resolved && !streq0(n->resolved, n->value) ? fcFmt(c, " [%s]", n->resolved) : n->resolved ? "" : " [not found on this machine]", why,
        n->risk ? ", and " : "", n->risk ? n->risk : "");
}
static const char* auNeedText(FcCtx* c, const AuNeed* n) { return pjPrintable(c, auNeedLine(c, n)); }   /* (it is somebody else's text: nothing in it moves the cursor) */
/* what is known of the scripts of a file: made once in a run */
typedef struct AuConsent {
    const char* file; const char* root; const char* name; FcList* owners; FcList* needs; const char* hash;
    AuTrust* trust; AuTrusted* entry; const char* level; const char* origin;
    FcList* open;                  /* AuNeed*: what nobody has confirmed */
    bool warned;                   /* the user has seen that its publisher is not known */
    bool changed;                  /* the scripts are not those of the last time */
} AuConsent;
static AuConsent* auConsentOf(FcCtx* c, const TcOptions* o, PjWorkspace* w, const char* file) {
    AuConsent* a = (AuConsent*)fcAlloc(c, sizeof *a);
    bool all;
    int i, k;
    a->file = pjFull(c, file, ".");
    a->root = pjTrimEndSep(c, fcDirectoryName(c, a->file));
    a->name = w->solution ? w->solution->name : w->members->count > 0 ? ((PjLoaded*)w->members->items[0])->project->name : "";
    a->owners = auOwners(c, o, w, a->root);
    a->needs = auNeeds(c, a->owners, a->root);
    a->hash = auHash(c, o, a->owners, a->needs, a->root);
    a->trust = auTrustLoad(c);
    a->entry = auTrustedOf(c, a->trust, a->file, false);
    a->level = auLevelOf(c, a->trust, a->file, a->entry);
    a->origin = auOriginOf(c, a->trust, a->file, a->entry);
    a->open = fcListNew(c);
    a->warned = (a->entry && a->entry->warned) || (auSolutionOf(c, a->trust, a->file) && auSolutionOf(c, a->trust, a->file)->warned);
    a->changed = a->entry && a->entry->hash && !streq0(a->entry->hash, a->hash);
    if (streq0(a->level, "own")) return a;
    all = a->changed && a->entry->needs->count > 0;   /* (what was allowed may do something else now) */
    if (all) {
        /* only `needs` has grown: the hash of the scripts with what was confirmed is the one of the last time */
        FcList* before = fcListNew(c);
        for (i = 0; i < a->needs->count; i++)
            for (k = 0; k < a->entry->needs->count; k++)
                if (auSameNeed((const AuNeed*)a->needs->items[i], (const AuNeed*)a->entry->needs->items[k])) { fcListAdd(c, before, a->needs->items[i]); break; }
        if (streq0(auHash(c, o, a->owners, before, a->root), a->entry->hash)) all = false;
    }
    for (i = 0; i < a->needs->count; i++) {
        bool known = false;
        for (k = 0; !all && a->entry && k < a->entry->needs->count; k++) if (auSameNeed((const AuNeed*)a->needs->items[i], (const AuNeed*)a->entry->needs->items[k])) known = true;
        if (!known) fcListAdd(c, a->open, a->needs->items[i]);
    }
    return a;
}
/* names with characters that a question cannot show as they are: nothing of it runs or is confirmed. NULL: good */
static const char* auNamesProblem(FcCtx* c, const AuConsent* a) {
    int i, k;
    const char* bad = pjHasControl(a->file) ? a->file : pjHasControl(a->name) ? a->name : NULL;
    for (i = 0; i < a->owners->count && !bad; i++) {
        const AuOwner* x = (const AuOwner*)a->owners->items[i];
        if (pjHasControl(x->name)) bad = x->name;
        else if (pjHasControl(x->rel)) bad = x->rel;
        for (k = 0; auHasScript(x) && k < x->files->count && !bad; k++) if (pjHasControl((const char*)x->files->items[k])) bad = pjRelative(c, a->root, (const char*)x->files->items[k]);
    }
    return bad ? fcFmt(c, "'%s' has a line break or a control character: its scripts do not run.", pjPrintable(c, bad)) : NULL;
}
/* remembers that these scripts, with all they need, may run */
static bool auConfirm(FcCtx* c, AuConsent* a) {
    a->trust = auTrustLoad(c);   /* (another forge may have written it) */
    a->entry = auTrustedOf(c, a->trust, a->file, true);
    a->entry->warned = true; a->entry->hash = a->hash; a->entry->needs = a->needs;
    a->open = fcListNew(c);
    a->changed = false;
    return auTrustSave(c, a->trust);
}
static const char* auWhoText(FcCtx* c, const AuConsent* a) {
    return streq0(a->level, "known") ? fcFmt(c, "%s comes from a publisher you know (%s).", a->name, auPublisherOf(c, a->origin))
        : fcFmt(c, "The publisher of %s is not known.", a->name);
}

/* ---- `forge trust` ---- */
/* (tools/secrets.c) */
static const char* seGet(FcCtx* c, const char* file, const char* name, size_t* n);
typedef enum { SE_FAILED, SE_ENCRYPTED, SE_PLAIN } SeKept;
static SeKept seSet(FcCtx* c, const char* file, const char* name, const char* value, size_t n, bool onlyEncrypted);
static bool seIsEncrypted(void);
static const char* seFile(FcCtx* c);
static bool seRemove(FcCtx* c, const char* file, const char* name);
static const char* seRead(FcCtx* c, const char* question, size_t* n);
/* what the user reads before he types a secret where nothing encrypts it (a machine without a key ring), "" elsewhere */
static const char* auPlainHint(FcCtx* c) {
    return seIsEncrypted() ? "" : fcFmt(c, "There is no key ring on this machine: the secret will stand unencrypted in %s, which only your account can read.\n", seFile(c));
}
/* keeps (value NULL: forgets) a secret for a solution, and its name in trust.json; SE_FAILED: it cannot be written; onlyEncrypted: see seSet */
static SeKept auKeepSecret(FcCtx* c, const char* file, const char* name, const char* value, size_t n, bool onlyEncrypted) {
    AuTrust* t;
    AuTrusted* p;
    SeKept kept = value ? seSet(c, file, name, value, n, onlyEncrypted) : seRemove(c, file, name) ? SE_ENCRYPTED : SE_FAILED;
    int i;
    if (kept == SE_FAILED || (kept == SE_PLAIN && onlyEncrypted)) return kept;
    t = auTrustLoad(c);
    p = auTrustedOf(c, t, file, value != NULL);
    if (!p) return kept;
    for (i = p->secrets->count - 1; i >= 0; i--) if (streq0(pjSecretVariable(c, (const char*)p->secrets->items[i]), pjSecretVariable(c, name))) fcListRemoveAt(p->secrets, i);
    if (value) fcListAdd(c, p->secrets, (void*)name);
    return auTrustSave(c, t) ? kept : SE_FAILED;
}
static int auTrustError(FcCtx* c, const char* message) { FcBuf u = {0}; (void)c; fcBufStr(&u, ""); fcOut8(&u, message); fprintf(stderr, "forge trust: %s\n", u.p); fcBufFree(&u); return 2; }
static void auSay(const char* line) { FcBuf u = {0}; fcBufStr(&u, ""); fcOut8(&u, line); printf("%s\n", u.p); fcBufFree(&u); }
static bool auAsk(const char* question) {
    char answer[32];
    fprintf(stderr, "%s [y/N] ", question);
    fflush(stderr);
    if (!fgets(answer, sizeof answer, stdin)) return false;
    return answer[0] == 'y' || answer[0] == 'Y' || answer[0] == 'j' || answer[0] == 'J';
}
static int auTrustRun(FcCtx* c, int argc, char** argv) {
    const char* file = NULL;
    const char* publisher = NULL;
    const char* cloned = NULL;
    const char* secret = NULL;
    const char* expected = NULL;
    const char* problem;
    bool show = false, own = false, removing = false, json = false, onlyEncrypted = false;
    int i, k;
    AuTrust* t;
    AuConsent* a;
    AuTrusted* p;
    for (i = 2; i < argc; i++) {
        const char* s = argv[i];
        if (streq0(s, "--show")) show = true;
        else if (streq0(s, "--json")) json = true;
        else if (streq0(s, "--own")) own = true;
        else if (streq0(s, "--remove")) removing = true;
        else if (streq0(s, "--encrypted")) onlyEncrypted = true;
        else if (streq0(s, "--publisher") && i + 1 < argc) publisher = argv[++i];
        else if (streq0(s, "--cloned") && i + 1 < argc) cloned = argv[++i];
        else if (streq0(s, "--secret") && i + 1 < argc) secret = fcStr(c, argv[++i]);
        else if (streq0(s, "--hash") && i + 1 < argc) expected = argv[++i];
        else if (s[0] == '-' || file) return auTrustError(c, "usage: forge trust [<solution.firesln>|<project.fireproj>] [--show] [--hash <hash>] [--own] [--secret <name> [--encrypted]] [--remove] [--publisher <host/owner>] [--cloned <address>] [--json]");
        else file = fcStr(c, s);
    }
    t = auTrustLoad(c);
    if (publisher) {
        const char* who = auPublisherOf(c, publisher);
        bool there = false;
        if (!who || pjHasControl(who)) return auTrustError(c, fcFmt(c, "'%s' is no publisher (github.com/owner).", pjPrintable(c, publisher)));
        for (i = 0; i < t->publishers->count; i++) if (pjIEq((const char*)t->publishers->items[i], who)) { there = true; if (removing) { fcListRemoveAt(t->publishers, i); break; } }
        if (!there && !removing) fcListAdd(c, t->publishers, (void*)who);
        if (!auTrustSave(c, t)) return auTrustError(c, "trust.json cannot be written.");
        auSay(fcFmt(c, removing ? "%s is not known any more." : "%s is known: projects cloned from there are asked only for what goes beyond their frame.", who));
        return 0;
    }
    if (!file) {
        if (json) { FcBuf b = {0}; auTrustJson(c, t, true, &b); fwrite(b.p, 1, b.len, stdout); fcBufFree(&b); return 0; }
        for (i = 0; i < t->publishers->count; i++) auSay(fcFmt(c, "publisher  %s", (const char*)t->publishers->items[i]));
        for (i = 0; i < t->projects->count; i++) {
            const AuTrusted* e = (const AuTrusted*)t->projects->items[i];
            auSay(fcFmt(c, "%-10s %s%s", auLevelOf(c, t, e->file, e), e->file, nbFileExists(e->file) ? "" : " (gone)"));
            for (k = 0; k < e->needs->count; k++) auSay(fcFmt(c, "             may %s", auNeedText(c, (const AuNeed*)e->needs->items[k])));
            for (k = 0; k < e->secrets->count; k++) auSay(fcFmt(c, "             secret \"%s\" is kept", pjPrintable(c, (const char*)e->secrets->items[k])));
        }
        for (i = 0; i < t->clones->count; i++) auSay(fcFmt(c, "clone      %s from %s", ((const AuClone*)t->clones->items[i])->folder, pjPrintable(c, ((const AuClone*)t->clones->items[i])->origin)));
        if (t->publishers->count + t->projects->count == 0) auSay("Nothing is confirmed on this machine.");
        return 0;
    }
    file = pjFull(c, file, ".");
    if (pjHasControl(file)) return auTrustError(c, "the path has a line break or a control character.");
    if (secret) {
        size_t n = 0;
        const char* value;
        SeKept kept;
        if (!*secret || pjHasControl(secret)) return auTrustError(c, "--secret needs a name.");
        if (removing) {
            if (!auKeepSecret(c, file, secret, NULL, 0, false)) return auTrustError(c, "the secret cannot be removed.");
            auSay(fcFmt(c, "The secret \"%s\" is forgotten.", secret));
            return 0;
        }
        if (!pjIsProjectFile(file) || !nbFileExists(file)) return auTrustError(c, fcFmt(c, "%s is no solution (.firesln) or project (.fireproj).", file));
        value = seRead(c, fcFmt(c, "%sThe secret \"%s\" for the scripts of %s (not shown):", onlyEncrypted ? "" : auPlainHint(c), secret, pjFileName(file)), &n);
        if (!value) return auTrustError(c, "no secret came: nothing is changed.");
        kept = auKeepSecret(c, file, secret, value, n, onlyEncrypted);
        if (kept == SE_FAILED) return auTrustError(c, "the secret cannot be written.");
        if (kept == SE_PLAIN && onlyEncrypted) { auTrustError(c, "no key ring takes the secret: nothing is kept. Without --encrypted it is kept unencrypted."); return 4; }
        auSay(fcFmt(c, "The secret \"%s\" is kept for %s.", secret, pjFileName(file)));
        if (kept == SE_PLAIN) auSay(fcFmt(c, "It stands unencrypted in %s: no key ring took it. Only your account can read the file.", seFile(c)));
        return 0;
    }
    if (removing) {
        const AuTrusted* e = auTrustedOf(c, t, file, false);
        for (i = 0; e && i < e->secrets->count; i++) seRemove(c, file, (const char*)e->secrets->items[i]);
        for (i = 0; i < t->projects->count; i++) if (auSamePath(((AuTrusted*)t->projects->items[i])->file, file)) { fcListRemoveAt(t->projects, i); i--; }
        for (i = 0; i < t->clones->count; i++) if (auSamePath(((AuClone*)t->clones->items[i])->folder, file)) { fcListRemoveAt(t->clones, i); i--; }
        if (!auTrustSave(c, t)) return auTrustError(c, "trust.json cannot be written.");
        auSay(fcFmt(c, "%s: forgotten.", file));
        return 0;
    }
    if (cloned && nbDirExists(file)) {   /* (a repository: all that is in it) */
        AuClone* x = NULL;
        if (pjHasControl(cloned)) return auTrustError(c, "the address has a line break or a control character.");
        for (i = 0; i < t->clones->count; i++) if (auSamePath(((AuClone*)t->clones->items[i])->folder, pjTrimEndSep(c, file))) x = (AuClone*)t->clones->items[i];
        if (!x) { x = (AuClone*)fcAlloc(c, sizeof *x); x->folder = pjTrimEndSep(c, file); fcListAdd(c, t->clones, x); }
        x->origin = fcStr(c, cloned);
        return auTrustSave(c, t) ? 0 : auTrustError(c, "trust.json cannot be written.");
    }
    if (!pjIsProjectFile(file) || !nbFileExists(file)) return auTrustError(c, fcFmt(c, "%s is no solution (.firesln) or project (.fireproj).", file));
    if (cloned) {
        if (pjHasControl(cloned)) return auTrustError(c, "the address has a line break or a control character.");
        p = auTrustedOf(c, t, file, true);
        p->origin = fcStr(c, cloned);
        return auTrustSave(c, t) ? 0 : auTrustError(c, "trust.json cannot be written.");
    }
    if (own) {
        auTrustedOf(c, t, file, true)->level = "own";
        if (!auTrustSave(c, t)) return auTrustError(c, "trust.json cannot be written.");
        auSay(fcFmt(c, "%s is your own: its scripts run in their frame, with what they need, without a question.", file));
        return 0;
    }
    if (expected && !*expected) {   /* (a tool has shown that the publisher is not known, and no scripts: nothing they need is confirmed with it) */
        auTrustedOf(c, t, file, true)->warned = true;
        if (!auTrustSave(c, t)) return auTrustError(c, "trust.json cannot be written.");
        auSay(fcFmt(c, "%s: its publisher is not known; you are not warned again.", file));
        return 0;
    }
    a = auConsentOf(c, NULL, pjWorkspaceOpen(c, file), file);
    if ((problem = auNamesProblem(c, a)) != NULL) return auTrustError(c, problem);
    if (show) { auSay(a->hash); if (!json) for (i = 0; i < a->owners->count; i++) { const AuOwner* x = (const AuOwner*)a->owners->items[i]; if (x->s.build) auSay(fcFmt(c, "  %s", pjRelative(c, a->root, x->s.build))); if (x->s.publish) auSay(fcFmt(c, "  %s", pjRelative(c, a->root, x->s.publish))); } }
    for (i = 0; !json && i < a->needs->count; i++) auSay(fcFmt(c, "  %s may %s", pjPrintable(c, ((const AuNeed*)a->needs->items[i])->owner), auNeedText(c, (const AuNeed*)a->needs->items[i])));
    if (show) return 0;
    /* (what a tool has shown is confirmed, not what the files have become since) */
    if (expected && !pjIEq(expected, a->hash)) return auTrustError(c, fcFmt(c, "the scripts of %s have changed: their hash is %s now, not %s.", a->name, a->hash, pjPrintable(c, expected)));
    if (!expected && isatty(0) && isatty(2)) {
        auSay(auWhoText(c, a));
        fflush(stdout);
        if (!auAsk("May its scripts run with this?")) { fprintf(stderr, "Not confirmed.\n"); return 1; }
    }
    if (!auConfirm(c, a)) return auTrustError(c, "trust.json cannot be written.");
    auSay(fcFmt(c, "The scripts of %s are confirmed (%s).", a->name, a->hash));
    return 0;
}
static int auTrustMain(int argc, char** argv) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    volatile int result = 2;
    fcCtxInit(c);
    FC_TRY(c) {
        result = auTrustRun(c, argc, argv);
    } FC_CATCH(c) {
        result = auTrustError(c, c->err.message ? c->err.message : "?");
    } FC_END_TRY;
    fcCtxFree(c);
    return result;
}
