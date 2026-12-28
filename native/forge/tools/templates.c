/* native/forge/tools/templates.c - `forge templates` and `forge new` (docs/tools/templates.md): forge reads and enumerates the
 * templates, so that spark and the command line have the same ones. The templates are folders: `templates/` of the repository (what
 * ships with fire - `Templates/` next to forge in a distribution, `forge package-dist` puts it there), `~/spark/templates/` (the user's own), and
 * `templates/` of every installed package; each with `Code/<title>/` (files for a project that exists) and `Project/<title>/` (a whole project).
 *
 *   forge templates [--json] [--root <folder>]... [--no-user] [--no-packages]
 *   forge new <template> <folder> [--name <name>] [--project <name | file.fireproj>] [--solution] [--json] [--root <folder>]... [--no-user] [--no-packages]
 *
 * `new` with a code template makes its files in <folder> (the name default: the template's defaultName); with a project template the project
 * <folder>/<name>/<name>.fireproj (with --solution also <folder>/<name>.firesln, as File > New > Solution; the Empty template only so). */

typedef struct TmTemplate {
    bool project;               /* the scope: Project, else Code */
    const char* title; const char* description; const char* directory; const char* iconPath; const char* iconKey;
    const char* source; const char* package; const char* version;
    const char* defaultName; const char* extension; bool empty; int order; const char* type;
    const char* beside; const char* folder;   /* a code template whose files have their place (automation/): the folder below the nearest "project" or "solution" */
    FcList* references; bool addPackageReference; FcList* open; FcList* files;
} TmTemplate;

static FcList* tmSubdirs(FcCtx* c, const char* dir) {
    FcList* r = fcListNew(c);
    DIR* d = opendir(dir);
    struct dirent* e;
    if (!d) return r;
    while ((e = readdir(d)) != NULL) {
        const char* full;
        if (e->d_name[0] == '.') continue;
        full = nbCombine(c, dir, e->d_name);
        if (nbDirExists(full)) fcListAdd(c, r, (void*)fcStr(c, e->d_name));
    }
    closedir(d);
    if (r->count > 1) qsort(r->items, (size_t)r->count, sizeof(void*), fcCmpIgnoreCase);
    return r;
}
/* the subfolder of `parent` with this name, whatever its case (NULL: none) */
static const char* tmSubDir(FcCtx* c, const char* parent, const char* name) {
    FcList* dirs;
    int i;
    if (!nbDirExists(parent)) return NULL;
    if (nbDirExists(nbCombine(c, parent, name))) return nbCombine(c, parent, name);
    dirs = tmSubdirs(c, parent);
    for (i = 0; i < dirs->count; i++) if (gxIEq((const char*)dirs->items[i], name)) return nbCombine(c, parent, (const char*)dirs->items[i]);
    return NULL;
}
/* the files below a folder (relative, with '/'), without hidden ones (except .gitignore and .gitkeep), sorted ordinally */
static void tmFilesBelow(FcCtx* c, const char* dir, const char* rel, FcList* out) {
    DIR* d = opendir(dir);
    struct dirent* e;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        const char* name = e->d_name;
        const char* full;
        const char* r;
        if (streq0(name, ".") || streq0(name, "..")) continue;
        if (name[0] == '.' && name[1] && !fcStartsWith(name, ".gitignore") && !streq0(name, ".gitkeep")) continue;
        full = nbCombine(c, dir, name);
        r = *rel ? fcFmt(c, "%s/%s", rel, name) : fcStr(c, name);
        if (nbDirExists(full)) tmFilesBelow(c, full, r, out);
        else fcListAdd(c, out, (void*)r);
    }
    closedir(d);
}
static bool tmHasNamePlaceholder(const char* s) { return strstr(s, "$name$") || strstr(s, "__name__"); }
static const char* tmExtensionOf(FcCtx* c, const char* rel) {
    const char* name = fcBaseName(rel);
    const char* dot = strrchr(name, '.');
    return dot && dot != name ? fcStr(c, dot) : "";
}
static FcList* tmStrList(FcCtx* c, const FjValue* o, const char* name) {
    const FjValue* v = gxProp(o, name);
    FcList* r = fcListNew(c);
    int i;
    if (v && v->kind == FJK_ARRAY) for (i = 0; i < v->items->count; i++) if (((const FjValue*)v->items->items[i])->kind == FJK_STRING) fcListAdd(c, r, (void*)((const FjValue*)v->items->items[i])->text);
    return r;
}
static bool tmBool(const FjValue* o, const char* name, int* out) { const FjValue* v = gxProp(o, name); if (!v || (v->kind != FJK_TRUE && v->kind != FJK_FALSE)) return false; *out = v->kind == FJK_TRUE; return true; }
static const char* tmTrim(FcCtx* c, const char* s) { return s ? pjTrim(c, s) : NULL; }
static bool tmIsImage(const char* name) {
    const char* dot = strrchr(name, '.');
    return dot && (gxIEq(dot, ".png") || gxIEq(dot, ".bmp") || gxIEq(dot, ".gif"));
}
/* adds the template of a folder */
static void tmAdd(FcCtx* c, FcList* list, const char* dir, bool project, const char* package, const char* version) {
    TmTemplate* t;
    const FjValue* desc = NULL;
    size_t n = 0;
    uint8_t* text = fbReadFile(nbCombine(c, dir, "template.json"), &n);
    const char* icon;
    const char* title;
    const char* ext;
    int hidden = 0, flag, i;
    FcList* files = fcListNew(c);
    FcList* kept = fcListNew(c);
    if (text) {
        FjError error;
        const FjValue* v = fjParse(c, fcStrN(c, (const char*)text, n), &error, NULL);
        free(text);
        if (v && v->kind == FJK_OBJECT) desc = v;   /* (a file that cannot be read is an empty description) */
    }
    if (tmBool(desc, "hidden", &hidden) && hidden) return;
    t = (TmTemplate*)fcAlloc(c, sizeof *t);
    t->project = project;
    t->directory = dir;
    t->iconKey = project ? "project" : "file";
    icon = gxStr(desc, "icon");
    if (icon && !gxBlank(icon)) {
        const char* candidate = nbCombine(c, dir, icon);
        if (tmIsImage(icon) && nbFileExists(candidate)) t->iconPath = candidate;
        else if (!strchr(fcBaseName(icon), '.')) t->iconKey = fcAsciiLower(c, pjTrim(c, icon));
    }
    if (!t->iconPath) {
        if (nbFileExists(nbCombine(c, dir, "icon.png"))) t->iconPath = nbCombine(c, dir, "icon.png");
        else if (nbFileExists(nbCombine(c, dir, "template.png"))) t->iconPath = nbCombine(c, dir, "template.png");
    }
    tmFilesBelow(c, dir, "", files);
    for (i = 0; i < files->count; i++) {
        const char* rel = (const char*)files->items[i];
        if (gxIEq(rel, "template.json")) continue;
        if (t->iconPath && streq0(nbCombine(c, dir, rel), t->iconPath)) continue;
        fcListAdd(c, kept, (void*)rel);
    }
    if (kept->count > 1) qsort(kept->items, (size_t)kept->count, sizeof(void*), fcCmpOrdinal);
    t->files = kept;
    title = gxStr(desc, "title");
    t->title = gxBlank(title) ? fcBaseName(dir) : tmTrim(c, title);
    t->description = gxBlank(gxStr(desc, "description")) ? NULL : tmTrim(c, gxStr(desc, "description"));
    ext = gxStr(desc, "extension") ? gxStr(desc, "extension") : "";
    if (!project && !*ext) {
        const char* named = NULL;
        for (i = 0; i < kept->count && !named; i++) if (tmHasNamePlaceholder(fcBaseName((const char*)kept->items[i]))) named = (const char*)kept->items[i];
        if (!named && kept->count > 0) named = (const char*)kept->items[0];
        if (named) ext = tmExtensionOf(c, named);
    }
    if (*ext && ext[0] != '.') ext = fcFmt(c, ".%s", ext);
    t->extension = ext;
    t->source = !package ? "Local" : !version ? fcFmt(c, "From %s", package) : fcFmt(c, "From %s %s", package, version);
    t->package = package;
    t->version = version;
    if (!gxBlank(gxStr(desc, "beside"))) t->beside = gxStr(desc, "beside");
    if (!gxBlank(gxStr(desc, "folder"))) t->folder = gxStr(desc, "folder");
    if (!gxBlank(gxStr(desc, "defaultName"))) t->defaultName = tmTrim(c, gxStr(desc, "defaultName"));
    else {
        FcBuf b = {0};
        const char* p;
        fcBufStr(&b, "");
        for (p = t->title; *p; p++) if (*p != ' ') fcBufChar(&b, *p);
        t->defaultName = fcBufDone(c, &b);
    }
    t->empty = tmBool(desc, "empty", &flag) && flag;
    t->order = 100;
    { const FjValue* o = gxProp(desc, "order"); int v; if (o && fjTryGetInt32(o, &v)) t->order = v; }
    t->type = gxStr(desc, "type");
    t->references = tmStrList(c, desc, "references");
    t->addPackageReference = package != NULL && !(tmBool(desc, "addPackageReference", &flag) && !flag);
    t->open = tmStrList(c, desc, "open");
    fcListAdd(c, list, t);
}
static void tmScanScopes(FcCtx* c, const char* folder, FcList* list, const char* package, const char* version) {
    const char* code = tmSubDir(c, folder, "Code");
    static const char* const projectNames[] = { "Project", "Projekt" };
    int i, k;
    if (code) { FcList* dirs = tmSubdirs(c, code); for (i = 0; i < dirs->count; i++) tmAdd(c, list, nbCombine(c, code, (const char*)dirs->items[i]), false, package, version); }
    for (k = 0; k < 2; k++) {
        const char* project = tmSubDir(c, folder, projectNames[k]);
        if (k == 1 && project && tmSubDir(c, folder, projectNames[0]) && streq0(project, tmSubDir(c, folder, projectNames[0]))) continue;
        if (project) { FcList* dirs = tmSubdirs(c, project); for (i = 0; i < dirs->count; i++) tmAdd(c, list, nbCombine(c, project, (const char*)dirs->items[i]), true, package, version); }
    }
}
/* `Name_1.2.3.4` -> (Name, 1.2.3.4) */
static void tmParsePackageFolder(FcCtx* c, const char* folder, const char** name, const char** version) {
    const char* cut = strrchr(folder, '_');
    if (cut && cut > folder && isdigit((unsigned char)cut[1])) { *name = fcStrN(c, folder, (size_t)(cut - folder)); *version = fcStr(c, cut + 1); }
    else { *name = folder; *version = NULL; }
}
static void tmScanRoot(FcCtx* c, const char* root, FcList* list) {
    const char* packages;
    int i;
    if (!root || !nbDirExists(root)) return;
    tmScanScopes(c, root, list, NULL, NULL);
    if ((packages = tmSubDir(c, root, "Package")) != NULL) {
        FcList* dirs = tmSubdirs(c, packages);
        for (i = 0; i < dirs->count; i++) {
            const char* name;
            const char* version;
            tmParsePackageFolder(c, (const char*)dirs->items[i], &name, &version);
            tmScanScopes(c, nbCombine(c, packages, (const char*)dirs->items[i]), list, name, version);
        }
    }
}
static int tmCmp(const TmTemplate* a, const TmTemplate* b) {
    int r = (a->project ? 1 : 0) - (b->project ? 1 : 0);
    if (r == 0) r = a->order < b->order ? -1 : a->order > b->order ? 1 : 0;
    if (r == 0) r = fcCmpIgnoreCase(&a->title, &b->title);
    if (r == 0) r = fcCmpIgnoreCase(&a->source, &b->source);
    return r;
}
/* the templates that ship with fire: --builtin, FIRE_TEMPLATES, Templates/ next to forge (a distribution), templates/ of the repository (native/..) */
static const char* tmBuiltinRoot(FcCtx* c) {
    const char* e = getenv("FIRE_TEMPLATES");
    if (e && *e) return e;
    if (nbBaseDirectory && nbDirExists(nbCombine(c, nbBaseDirectory, "Templates"))) return nbCombine(c, nbBaseDirectory, "Templates");
    if (nbNativeRoot && nbDirExists(nbCombine(c, fcDirectoryName(c, nbNativeRoot), "templates"))) return nbCombine(c, fcDirectoryName(c, nbNativeRoot), "templates");
    return NULL;
}
typedef struct TmOptions { FcList* roots; bool noUser, noPackages, rootsGiven; const char* store; } TmOptions;
/* tmLoad */
static FcList* tmLoad(FcCtx* c, const TmOptions* o) {
    FcList* list = fcListNew(c);
    int i, k;
    if (!o->rootsGiven) tmScanRoot(c, tmBuiltinRoot(c), list);
    for (i = 0; i < o->roots->count; i++) tmScanRoot(c, (const char*)o->roots->items[i], list);
    if (!o->noUser && getenv("HOME") && *getenv("HOME")) tmScanRoot(c, nbCombine(c, nbCombine(c, getenv("HOME"), "spark"), "templates"), list);
    if (!o->noPackages && o->store) {
        FcList* dirs = tmSubdirs(c, o->store);
        for (i = 0; i < dirs->count; i++) {
            const char* dir = nbCombine(c, o->store, (const char*)dirs->items[i]);
            const char* folder = tmSubDir(c, dir, "templates");
            size_t n = 0;
            uint8_t* json;
            const char* name = (const char*)dirs->items[i];
            const char* version = NULL;
            if (!folder) continue;
            if ((json = fbReadFile(nbCombine(c, dir, "package.json"), &n)) != NULL) {
                FjError error;
                const FjValue* v = fjParse(c, fcStrN(c, (const char*)json, n), &error, NULL);
                free(json);
                if (v && v->kind == FJK_OBJECT) { if (gxStr(v, "name")) name = gxStr(v, "name"); version = gxStr(v, "version"); }
            }
            tmScanScopes(c, folder, list, name, version);
        }
    }
    /* (a stable sort) */
    for (i = 1; i < list->count; i++) {
        void* x = list->items[i];
        for (k = i; k > 0 && tmCmp((const TmTemplate*)list->items[k - 1], (const TmTemplate*)x) > 0; k--) list->items[k] = list->items[k - 1];
        list->items[k] = x;
    }
    return list;
}

/* ---- TemplateValues ---- */
static const char* tmIdentOf(FcCtx* c, const char* name) {
    FcBuf b = {0};
    const unsigned char* p = (const unsigned char*)name;
    const char* s;
    fcBufStr(&b, "");
    while (*p) {
        uint16_t u = fc8Next(&p);
        fcBufChar(&b, (u < 128 && (isalnum(u) || u == '_')) ? (char)u : '_');
    }
    s = fcBufDone(c, &b);
    if (!*s || !isalpha((unsigned char)s[0])) s = fcFmt(c, "L%s", s);
    return s;
}
#define TM_KEYS 10
typedef struct TmValues { const char* keys[TM_KEYS]; const char* values[TM_KEYS]; const char* ns; } TmValues;
static void tmValues(FcCtx* c, TmValues* v, const char* name, const char* project, const char* ns) {
    const char* ident = tmIdentOf(c, name);
    char year[16], date[32];
    time_t now = time(NULL);
    struct tm* t = localtime(&now);
    char* cls = (char*)fcStr(c, ident);
    const char* pr = project ? project : "";
    cls[0] = (char)toupper((unsigned char)cls[0]);
    strftime(year, sizeof year, "%Y", t);
    strftime(date, sizeof date, "%Y-%m-%d", t);
    v->keys[0] = "name"; v->values[0] = name;
    v->keys[1] = "ident"; v->values[1] = ident;
    v->keys[2] = "class"; v->values[2] = cls;
    v->keys[3] = "identlower"; v->values[3] = fcAsciiLower(c, ident);
    v->keys[4] = "project"; v->values[4] = pr;
    v->keys[5] = "projectident"; v->values[5] = *pr ? tmIdentOf(c, pr) : "";
    v->keys[6] = "year"; v->values[6] = fcStr(c, year);
    v->keys[7] = "date"; v->values[7] = fcStr(c, date);
    /* the namespace of a file in a project (settings.defaultNamespace, else the name of the project - pjDefaultNamespace); "" outside of a project */
    v->ns = ns ? ns : "";
    v->keys[8] = "namespace"; v->values[8] = v->ns;
    v->keys[9] = "namespaceAttr"; v->values[9] = *v->ns ? fcFmt(c, " namespace=\"%s\"", v->ns) : "";   /* (the attribute of the root element of a markup file) */
}
/* The lines `$namespaceBegin$` ... `$namespaceEnd$` (or `__namespaceBegin__`, `__namespaceEnd__`; each alone on its line) wrap what is between them: in a
 * project the namespace opens on the line of the first marker (`namespace Name {`), the lines between are indented by four spaces (empty lines stay empty)
 * and the namespace closes (`}`) on the line of the second; outside of a project (no namespace) the two lines just go. A begin without an end is dropped. */
static bool tmMarkerLine(const char* line, size_t len, const char* word) {
    size_t a = 0, b = len, w = strlen(word);
    while (a < b && (line[a] == ' ' || line[a] == '\t')) a++;
    while (b > a && (line[b - 1] == '\n' || line[b - 1] == '\r' || line[b - 1] == ' ' || line[b - 1] == '\t')) b--;
    return (b - a == w + 2 && line[a] == '$' && line[b - 1] == '$' && memcmp(line + a + 1, word, w) == 0)
        || (b - a == w + 4 && line[a] == '_' && line[a + 1] == '_' && line[b - 1] == '_' && line[b - 2] == '_' && memcmp(line + a + 2, word, w) == 0);
}
static const char* tmNamespaceBlocks(FcCtx* c, const TmValues* v, const char* text, size_t n) {
    FcBuf b = {0};
    size_t i = 0;
    bool inside = false;
    const char* eol = "\n";
    fcBufStr(&b, "");
    while (i < n) {
        size_t e = i;
        bool nl;
        while (e < n && text[e] != '\n') e++;
        nl = e < n;
        if (nl) e++;
        if (tmMarkerLine(text + i, e - i, "namespaceBegin") && !inside) {
            /* only with an end behind it */
            size_t k = e;
            bool closed = false;
            while (k < n && !closed) {
                size_t m = k;
                while (m < n && text[m] != '\n') m++;
                if (m < n) m++;
                if (tmMarkerLine(text + k, m - k, "namespaceEnd")) closed = true;
                k = m;
            }
            if (closed) {
                eol = (e - i >= 2 && text[e - 2] == '\r') ? "\r\n" : "\n";
                inside = true;
                if (*v->ns) { fcBufStr(&b, "namespace "); fcBufStr(&b, v->ns); fcBufStr(&b, " {"); fcBufStr(&b, eol); }
                i = e;
                continue;
            }
            i = e;
            continue;
        }
        if (inside && tmMarkerLine(text + i, e - i, "namespaceEnd")) {
            inside = false;
            if (*v->ns) { fcBufChar(&b, '}'); fcBufStr(&b, eol); }
            i = e;
            continue;
        }
        if (inside && *v->ns) {
            bool blank = true;
            size_t k;
            for (k = i; k < e; k++) if (text[k] != '\n' && text[k] != '\r') { blank = false; break; }
            if (!blank) fcBufStr(&b, "    ");
        }
        fcBufPut(&b, text + i, e - i);
        i = e;
    }
    return fcBufDone(c, &b);
}
/* `$key$` or `__key__` of the keys replaced; anything else stays */
static const char* tmExpand(FcCtx* c, const TmValues* v, const char* text, size_t n) {
    FcBuf b = {0};
    size_t i = 0;
    int k;
    fcBufStr(&b, "");
    while (i < n) {
        bool done = false;
        if (text[i] == '$' || (text[i] == '_' && i + 1 < n && text[i + 1] == '_')) {
            for (k = 0; k < TM_KEYS && !done; k++) {
                size_t len = strlen(v->keys[k]);
                if (text[i] == '$' && i + len + 2 <= n && memcmp(text + i + 1, v->keys[k], len) == 0 && text[i + 1 + len] == '$') { fcBufStr(&b, v->values[k]); i += len + 2; done = true; }
                else if (text[i] == '_' && i + len + 4 <= n && memcmp(text + i + 2, v->keys[k], len) == 0 && text[i + 2 + len] == '_' && text[i + 3 + len] == '_') { fcBufStr(&b, v->values[k]); i += len + 4; done = true; }
            }
        }
        if (!done) fcBufChar(&b, text[i++]);
    }
    return fcBufDone(c, &b);
}
/* the namespace of new code files of a project (pjDefaultNamespace: settings.defaultNamespace of the project file, else its name); a project file that cannot be read
 * is not a reason to refuse the file: its name stands in */
static const char* tmNamespaceOfProjectFile(FcCtx* c, const char* projectFile) {
    const char* volatile r = NULL;
    FC_TRY(c) {
        const PjProject* pr = pjProjectLoad(c, projectFile);
        r = pjDefaultNamespace(c, pr->settings, pr->name);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
        r = pjNamespaceOfName(c, pjStem(c, projectFile));
    } FC_END_TRY;
    return r;
}
/* ProjectTemplates.CheckName (NULL: fine) */
static const char* tmCheckName(FcCtx* c, const char* name) {
    if (!name || gxBlank(name)) return "The name is empty.";
    if (!streq0(name, pjTrim(c, name))) return "The name must not start or end with a space.";
    if (strchr(name, '/') || strchr(name, '\\') || strchr(name, ':') || strchr(name, '*') || strchr(name, '?') || strchr(name, '"') || strchr(name, '<') || strchr(name, '>') || strchr(name, '|'))
        return fcFmt(c, "The name '%s' has characters that a file or folder name cannot have.", name);
    if (name[0] == '.' || name[strlen(name) - 1] == '.') return "The name must not start or end with a dot.";
    return NULL;
}
/* TemplateInstaller.Instantiate: the files of the template into `target` - nothing written when one exists or would leave the folder; the made files */
static FcList* tmInstantiate(FcCtx* c, const TmTemplate* t, const char* target, const TmValues* v) {
    const char* root = pjFull(c, target, ".");
    FcList* sources = fcListNew(c);
    FcList* targets = fcListNew(c);
    int i;
    for (i = 0; i < t->files->count; i++) {
        const char* rel = (const char*)t->files->items[i];
        const char* expanded = tmExpand(c, v, rel, strlen(rel));
        const char* full = pjFull(c, expanded, root);
        FcList* parts = fgSplit(c, expanded, '/');
        int k;
        if (!fcStartsWith(full, fcFmt(c, "%s/", root))) pjThrow(c, fcFmt(c, "The template '%s' would write '%s' outside of the folder.", t->title, expanded));
        for (k = 0; k < parts->count; k++) if (!*(const char*)parts->items[k] || streq0((const char*)parts->items[k], "..")) pjThrow(c, fcFmt(c, "'%s' is not a file name that the template '%s' can make.", expanded, t->title));
        if (nbFileExists(full)) pjThrow(c, fcFmt(c, "'%s' exists already.", full));
        fcListAdd(c, sources, (void*)nbCombine(c, t->directory, rel));
        fcListAdd(c, targets, (void*)full);
    }
    for (i = 0; i < sources->count; i++) {
        size_t n = 0, k;
        uint8_t* bytes = fbReadFile((const char*)sources->items[i], &n);
        bool isText = true;
        const char* to = (const char*)targets->items[i];
        nbMkdirs(c, fcDirectoryName(c, to));
        for (k = 0; k < n && k < 8000; k++) if (bytes[k] == 0) isText = false;
        if (isText && n) {
            bool bom = n >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF;
            const char* wrapped = tmNamespaceBlocks(c, v, (const char*)bytes + (bom ? 3 : 0), n - (bom ? 3 : 0));
            const char* body = tmExpand(c, v, wrapped, strlen(wrapped));
            FcBuf b = {0};
            fcBufStr(&b, "");
            if (bom) fcBufPut(&b, "\xEF\xBB\xBF", 3);
            fcBufStr(&b, body);
            if (!nbWriteBytes(c, to, b.p, b.len)) { fcBufFree(&b); free(bytes); pjThrow(c, fcFmt(c, "Cannot write '%s'.", to)); }
            fcBufFree(&b);
        } else if (!nbWriteBytes(c, to, bytes ? bytes : (const uint8_t*)"", n)) { free(bytes); pjThrow(c, fcFmt(c, "Cannot write '%s'.", to)); }
        free(bytes);
    }
    return targets;
}
/* the files to open afterwards: the template's `open` (expanded, those that exist), else the first that was made */
static FcList* tmFilesToOpen(FcCtx* c, const TmTemplate* t, const char* dir, const TmValues* v, const FcList* made) {
    FcList* r = fcListNew(c);
    int i;
    if (t->open->count == 0) { if (made->count > 0) fcListAdd(c, r, made->items[0]); return r; }
    for (i = 0; i < t->open->count; i++) {
        const char* o = (const char*)t->open->items[i];
        const char* full = pjFull(c, tmExpand(c, v, o, strlen(o)), pjFull(c, dir, "."));
        if (nbFileExists(full)) fcListAdd(c, r, (void*)full);
    }
    return r;
}
/* a reference to a package added to a project file (written again, indented) */
static void tmAddReferences(FcCtx* c, const char* projectPath, const TmTemplate* t) {
    FcList* wanted = fcListNew(c);
    FcList* versions = fcListNew(c);
    const char* text = pjReadAllText(c, projectPath);
    FjError error;
    FjValue* root;
    FjValue* refs;
    bool changed = false;
    int i, k;
    PkW w;
    if (t->addPackageReference && t->package) { fcListAdd(c, wanted, (void*)t->package); fcListAdd(c, versions, (void*)t->version); }
    for (i = 0; i < t->references->count; i++) { fcListAdd(c, wanted, t->references->items[i]); fcListAdd(c, versions, NULL); }
    if (wanted->count == 0 || !text) return;
    root = fjParse(c, text, &error, NULL);
    if (!root || root->kind != FJK_OBJECT) return;
    refs = (FjValue*)gxProp(root, "references");
    if (!refs || refs->kind != FJK_ARRAY) {
        refs = (FjValue*)fcAlloc(c, sizeof *refs);
        refs->kind = FJK_ARRAY; refs->items = fcListNew(c);
        fcListAdd(c, root->names, (void*)"references");
        fcListAdd(c, root->items, refs);
    }
    for (i = 0; i < wanted->count; i++) {
        bool have = false;
        FjValue* o;
        for (k = 0; k < refs->items->count; k++) { const char* p = gxStr((const FjValue*)refs->items->items[k], "package"); if (p && gxIEq(p, (const char*)wanted->items[i])) have = true; }
        if (have) continue;
        o = (FjValue*)fcAlloc(c, sizeof *o);
        o->kind = FJK_OBJECT; o->names = fcListNew(c); o->items = fcListNew(c);
        {
            FjValue* s = (FjValue*)fcAlloc(c, sizeof *s);
            s->kind = FJK_STRING; s->text = (const char*)wanted->items[i];
            fcListAdd(c, o->names, (void*)"package"); fcListAdd(c, o->items, s);
        }
        if (versions->items[i]) {
            FjValue* s = (FjValue*)fcAlloc(c, sizeof *s);
            s->kind = FJK_STRING; s->text = (const char*)versions->items[i];
            fcListAdd(c, o->names, (void*)"version"); fcListAdd(c, o->items, s);
        }
        fcListAdd(c, refs->items, o);
        changed = true;
    }
    if (!changed) return;
    memset(&w, 0, sizeof w);
    fcBufStr(&w.b, "");
    pkWValue(&w, root);
    fcBufChar(&w.b, '\n');
    nbWriteText(c, projectPath, fcStr(c, w.b.p));
    fcBufFree(&w.b);
}
/* TemplateInstaller.CreateProject: <parent>/<name>/ with the files and <name>.fireproj (the template's own, renamed, or a new one) */
static const char* tmCreateProject(FcCtx* c, const TmTemplate* t, const char* parent, const char* name, FcList* made) {
    const char* problem = tmCheckName(c, name);
    const char* directory;
    const char* projectPath;
    TmValues v;
    FcList* files;
    int i;
    if (!t->project) pjThrow(c, fcFmt(c, "'%s' is not a template for a project.", t->title));
    if (t->empty) pjThrow(c, "The empty template has no project.");
    if (problem) pjThrow(c, problem);
    directory = pjFull(c, name, pjFull(c, parent, "."));
    projectPath = nbCombine(c, directory, fcFmt(c, "%s.fireproj", name));
    if (nbFileExists(projectPath)) pjThrow(c, fcFmt(c, "'%s' exists already.", projectPath));
    nbMkdirs(c, directory);
    tmValues(c, &v, name, name, pjNamespaceOfName(c, name));
    files = tmInstantiate(c, t, directory, &v);
    for (i = 0; i < files->count; i++) fcListAdd(c, made, files->items[i]);
    if (!nbFileExists(projectPath)) {
        FcList* own = fcListNew(c);
        DIR* d = opendir(directory);
        struct dirent* e;
        if (d) { while ((e = readdir(d)) != NULL) { size_t n = strlen(e->d_name); if (n > 9 && gxIEq(e->d_name + n - 9, ".fireproj")) fcListAdd(c, own, (void*)nbCombine(c, directory, e->d_name)); } closedir(d); }
        if (own->count == 1) {
            rename((const char*)own->items[0], projectPath);
            for (i = 0; i < made->count; i++) if (streq0((const char*)made->items[i], (const char*)own->items[0])) made->items[i] = (void*)projectPath;
        } else if (own->count > 1) pjThrow(c, fcFmt(c, "The template '%s' makes more than one project file; name the one of the project '%s.fireproj'.", t->title, name));
        else {
            nbWriteText(c, projectPath, fcFmt(c, "{\n  \"format\": 1,\n  \"name\": %s,\n  \"type\": \"%s\"\n}\n", fcFmt(c, "\"%s\"", name), t->type && gxIEq(t->type, "library") ? "library" : "exe"));
            fcListAdd(c, made, (void*)projectPath);
        }
    }
    tmAddReferences(c, projectPath, t);
    return projectPath;
}
/* TemplateInstaller.CreateSolution: <folder>/<name>.firesln and (unless the template is the empty one) the project <folder>/<name>/ */
static const char* tmCreateSolution(FcCtx* c, const TmTemplate* t, const char* folder, const char* name, FcList* made) {
    const char* problem = tmCheckName(c, name);
    const char* full = pjFull(c, folder, ".");
    const char* solutionPath = nbCombine(c, full, fcFmt(c, "%s.firesln", name));
    FcBuf b = {0};
    if (problem) pjThrow(c, problem);
    if (nbFileExists(solutionPath)) pjThrow(c, fcFmt(c, "'%s' exists already.", solutionPath));
    nbMkdirs(c, full);
    fcBufStr(&b, "");
    fcBufStr(&b, "{\n  \"format\": 1,\n  \"name\": ");
    fjEscape(&b, name, true);
    fcBufStr(&b, ",\n  \"projects\": [");
    if (!t->empty) {
        const char* projectPath = tmCreateProject(c, t, full, name, made);
        fcBufStr(&b, "\n    ");
        fjEscape(&b, pjRelative(c, full, projectPath), true);
        fcBufStr(&b, "\n  ");
    }
    fcBufStr(&b, "]\n}\n");
    nbWriteText(c, solutionPath, fcStr(c, b.p));
    fcBufFree(&b);
    fcListAdd(c, made, (void*)solutionPath);
    return solutionPath;
}

static void tmWriteJson(FcCtx* c, PkW* w, const TmTemplate* t) {
    int i;
    pkWStart(w, '{');
    pkWName(w, "scope"); pkWStr(w, t->project ? "project" : "code");
    pkWName(w, "title"); pkWStr(w, t->title);
    pkWName(w, "id"); pkWStr(w, t->package ? fcFmt(c, "%s:%s/%s", t->package, t->project ? "Project" : "Code", t->title) : fcFmt(c, "%s/%s", t->project ? "Project" : "Code", t->title));
    pkWName(w, "description"); if (t->description) pkWStr(w, t->description); else pkWRaw(w, "null");
    pkWName(w, "directory"); pkWStr(w, t->directory);
    pkWName(w, "icon"); if (t->iconPath) pkWStr(w, t->iconPath); else pkWRaw(w, "null");
    pkWName(w, "iconKey"); pkWStr(w, t->iconKey);
    pkWName(w, "source"); pkWStr(w, t->source);
    pkWName(w, "package"); if (t->package) pkWStr(w, t->package); else pkWRaw(w, "null");
    pkWName(w, "version"); if (t->version) pkWStr(w, t->version); else pkWRaw(w, "null");
    pkWName(w, "defaultName"); pkWStr(w, t->defaultName);
    pkWName(w, "extension"); pkWStr(w, t->extension);
    pkWName(w, "empty"); pkWBool(w, t->empty);
    pkWName(w, "order"); pkWInt(w, t->order);
    pkWName(w, "type"); if (t->type) pkWStr(w, t->type); else pkWRaw(w, "null");
    pkWName(w, "references"); pkWStrList(w, t->references);
    pkWName(w, "addPackageReference"); pkWBool(w, t->addPackageReference);
    pkWName(w, "open"); pkWStrList(w, t->open);
    pkWName(w, "files"); pkWStart(w, '['); for (i = 0; i < t->files->count; i++) pkWStr(w, (const char*)t->files->items[i]); pkWEnd(w, ']');
    pkWEnd(w, '}');
}
static int tmParseOptions(int argc, char** argv, int from, TmOptions* o, FcCtx* c, const char* store, FcList* rest, bool* json, const char** name, const char** project, bool* solution) {
    int i;
    o->roots = fcListNew(c);
    o->store = store;
    for (i = from; i < argc; i++) {
        const char* a = argv[i];
        if (streq0(a, "--json")) *json = true;
        else if (streq0(a, "--root") && i + 1 < argc) { fcListAdd(c, o->roots, (void*)pjFull(c, argv[++i], ".")); o->rootsGiven = true; }
        else if (streq0(a, "--no-user")) o->noUser = true;
        else if (streq0(a, "--no-packages")) o->noPackages = true;
        else if (name && streq0(a, "--name") && i + 1 < argc) *name = argv[++i];
        else if (project && streq0(a, "--project") && i + 1 < argc) *project = argv[++i];
        else if (solution && streq0(a, "--solution")) *solution = true;
        else if (a[0] == '-') { fprintf(stderr, "forge %s: unknown option '%s'\n", argv[1], a); return 2; }
        else fcListAdd(c, rest, (void*)a);
    }
    return 0;
}
/* `forge templates` */
static int tmTemplatesMain(int argc, char** argv, const char* store) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    TmOptions o;
    FcList* rest;
    FcList* list;
    bool json = false;
    int i;
    fcCtxInit(c);
    memset(&o, 0, sizeof o);
    rest = fcListNew(c);
    if (tmParseOptions(argc, argv, 2, &o, c, store, rest, &json, NULL, NULL, NULL)) { fcCtxFree(c); return 2; }
    list = tmLoad(c, &o);
    if (json) {
        PkW w;
        memset(&w, 0, sizeof w);
        fcBufStr(&w.b, "");
        pkWStart(&w, '{');
        pkWName(&w, "builtin"); if (tmBuiltinRoot(c) && !o.rootsGiven) pkWStr(&w, pjFull(c, tmBuiltinRoot(c), ".")); else pkWRaw(&w, "null");
        pkWName(&w, "templates");
        pkWStart(&w, '[');
        for (i = 0; i < list->count; i++) tmWriteJson(c, &w, (const TmTemplate*)list->items[i]);
        pkWEnd(&w, ']');
        pkWEnd(&w, '}');
        fcBufChar(&w.b, '\n');
        fwrite(w.b.p, 1, w.b.len, stdout);
        fcBufFree(&w.b);
    } else {
        for (i = 0; i < list->count; i++) {
            const TmTemplate* t = (const TmTemplate*)list->items[i];
            printf("%-8s %-24s %-14s %s\n", t->project ? "project" : "code", t->title, t->package ? t->source : "", t->description ? t->description : "");
        }
    }
    fcCtxFree(c);
    return 0;
}
/* the template a name means: "Fire Class", "Code/Fire Class", "Project/Library", "<package>:<title>" (not case sensitive) */
static const TmTemplate* tmFind(FcCtx* c, FcList* list, const char* spec, bool solution) {
    const char* package = NULL;
    const char* title = spec;
    int scope = -1, i;
    const char* colon = strchr(spec, ':');
    if (colon) { package = fcStrN(c, spec, (size_t)(colon - spec)); title = colon + 1; }
    if (fcStartsWith(title, "Code/") || fcStartsWith(title, "code/")) { scope = 0; title += 5; }
    else if (fcStartsWith(title, "Project/") || fcStartsWith(title, "project/")) { scope = 1; title += 8; }
    if (solution && scope < 0) scope = 1;
    for (i = 0; i < list->count; i++) {
        const TmTemplate* t = (const TmTemplate*)list->items[i];
        if (scope >= 0 && (t->project ? 1 : 0) != scope) continue;
        if (package && !(t->package && gxIEq(t->package, package))) continue;
        if (gxIEq(t->title, title)) return t;
    }
    return NULL;
}
/* the project or solution file nearest to a folder, upwards (NULL: none) */
static const char* tmNearest(FcCtx* c, const char* folder, const char* extension) {
    const char* dir = pjTrimEndSep(c, pjFull(c, folder, "."));
    for (;;) {
        FcList* files = fcListNew(c);
        FcList* folders = fcListNew(c);
        const char* best = NULL;
        const char* up;
        int i;
        if (nbDirExists(dir)) pjEnumerate(c, dir, files, folders);
        for (i = 0; i < files->count; i++) { const char* f = (const char*)files->items[i]; if (gxIEq(pjExtension(c, f), extension) && (!best || strcmp(f, best) < 0)) best = f; }
        if (best) return nbCombine(c, dir, best);
        up = fcDirectoryName(c, dir);
        if (!up || !*up || streq0(up, dir)) return NULL;
        dir = up;
    }
}
/* `forge new` */
static int tmNewMain(int argc, char** argv, const char* store) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    TmOptions o;
    FcList* rest;
    FcList* made;
    bool json = false, solution = false;
    const char* name = NULL;
    const char* project = NULL;
    const char* volatile problem = NULL;
    const char* volatile result = NULL;
    FcList* volatile open = NULL;
    const TmTemplate* t;
    int i;
    fcCtxInit(c);
    memset(&o, 0, sizeof o);
    rest = fcListNew(c);
    made = fcListNew(c);
    if (tmParseOptions(argc, argv, 2, &o, c, store, rest, &json, &name, &project, &solution) || rest->count != 2) {
        if (rest->count != 2) fprintf(stderr, "usage: forge new <template> <folder> [--name <name>] [--project <name | file.fireproj>] [--solution] [--json]\n");
        fcCtxFree(c);
        return 2;
    }
    t = tmFind(c, tmLoad(c, &o), (const char*)rest->items[0], solution);
    if (!t) { fprintf(stderr, "There is no template '%s' (forge templates: the list).\n", (const char*)rest->items[0]); fcCtxFree(c); return 1; }
    FC_TRY(c) {
        const char* folder = (const char*)rest->items[1];
        if (solution) result = tmCreateSolution(c, t, folder, name ? name : t->defaultName, made);
        else if (t->project) {
            result = tmCreateProject(c, t, folder, name ? name : t->defaultName, made);
            { TmValues v; tmValues(c, &v, name ? name : t->defaultName, name ? name : t->defaultName, pjNamespaceOfName(c, name ? name : t->defaultName)); open = tmFilesToOpen(c, t, fcDirectoryName(c, result), &v, made); }
        } else {
            TmValues v;
            const char* n = name ? name : t->defaultName;
            const char* p = project;
            const char* bad = tmCheckName(c, n);
            const char* ns = NULL;
            if (bad) pjThrow(c, bad);
            if (t->beside) {
                bool ofSolution = gxIEq(t->beside, "solution");
                const char* owner = !ofSolution && p && fcEndsWith(pjLower(c, p), ".fireproj") ? pjFull(c, p, ".") : tmNearest(c, folder, ofSolution ? ".firesln" : ".fireproj");
                if (!owner) pjThrow(c, fcFmt(c, "'%s' belongs to a %s: there is none in '%s' or above it.", t->title, ofSolution ? "solution (.firesln)" : "project (.fireproj)", folder));
                folder = t->folder ? nbCombine(c, fcDirectoryName(c, owner), t->folder) : fcDirectoryName(c, owner);
            }
            /* --project with a file (spark gives the path): that project file, its name and its namespace - else the name of a project */
            if (p && strlen(p) > 9 && gxIEq(p + strlen(p) - 9, ".fireproj")) { const char* pf = pjFull(c, p, "."); p = pjStem(c, pf); ns = tmNamespaceOfProjectFile(c, pf); }
            if (!p) { const char* pf = gxProjectFileOf(c, nbCombine(c, pjFull(c, folder, "."), "x")); if (pf) { p = pjStem(c, pf); ns = tmNamespaceOfProjectFile(c, pf); } }
            if (!ns && p) ns = pjNamespaceOfName(c, p);   /* (--project NAME: the project is known by its name only) */
            tmValues(c, &v, n, p, ns);
            nbMkdirs(c, pjFull(c, folder, "."));
            {
                FcList* files = tmInstantiate(c, t, folder, &v);
                for (i = 0; i < files->count; i++) fcListAdd(c, made, files->items[i]);
            }
            open = tmFilesToOpen(c, t, folder, &v, made);
        }
        /* (made here, by this user: its scripts run without a question) */
        for (i = 0; i < made->count; i++) if (pjIsProjectFile((const char*)made->items[i])) auTrustOwn(c, (const char*)made->items[i]);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT && c->err.kind != FC_ERR_PACKAGE) fcRethrow(c);
        problem = c->err.message;
    } FC_END_TRY;
    if (problem) { fprintf(stderr, "%s\n", problem); fcCtxFree(c); return 1; }
    if (json) {
        PkW w;
        memset(&w, 0, sizeof w);
        fcBufStr(&w.b, "");
        pkWStart(&w, '{');
        pkWName(&w, "template"); pkWStr(&w, t->title);
        pkWName(&w, "scope"); pkWStr(&w, t->project ? "project" : "code");
        pkWName(&w, solution ? "solution" : "project"); if (result) pkWStr(&w, result); else pkWRaw(&w, "null");
        pkWName(&w, "made"); pkWStrList(&w, made);
        pkWName(&w, "open"); pkWStrList(&w, open);
        pkWEnd(&w, '}');
        fcBufChar(&w.b, '\n');
        fwrite(w.b.p, 1, w.b.len, stdout);
        fcBufFree(&w.b);
    } else for (i = 0; i < made->count; i++) printf("%s\n", (const char*)made->items[i]);
    fcCtxFree(c);
    return 0;
}
