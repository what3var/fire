/* native/forge/project/generators.c - the parts of a project file and of a package description that describe what a package adds to forge and to spark
 * (docs/spec/GENERATORS.md, docs/ROADMAP_IDE.md "Beschreibung und Auffinden" and "Generatoren und der Build"): `generators` at the top level (the source
 * generators and resource converters of the package, run by forge - tools/generate.c) and `spark` (editors, commands, new files, settings - read by spark,
 * checked here). Both are kept as JSON values (json.c) where they are read (projectmodel.c, manifest.c) and written back as they were (fpk.c); this file
 * reads the declarations and finds what is wrong with them. The same rules are in tools/ember/manifest.fire (GeneratorDeclaration, SparkDescription). */

typedef struct GxDecl {
    const char* className;    /* "Fsm.Generator" - as the class is named from outside its library */
    FcList* files;            /* the patterns of the file names ("*.fsm") */
    bool resource;            /* "output": "resource" (a converter); else "source" */
    const char* extension;    /* "extension" (".f3d"; NULL: none) - what the output is */
    const char* title;        /* NULL: none */
    const char* import;       /* "import": the import of the package that has the class (NULL: the package's first / the project's own) */
    const FjValue* options;   /* "options": an object (NULL: none) */
    int timeout, memory, output;   /* "limits": {"timeout": s, "memory": MB, "output": MB} - 0: the default (GENERATORS.md "Limits") */
    /* where it comes from (tools/generate.c fills these) */
    const char* package;      /* the package or project name */
    const char* dir;          /* the folder of the package or project */
    const char* projectFile;  /* a project library: its .fireproj; NULL: an installed package */
} GxDecl;

/* the limits of a generator's process (GENERATORS.md "Limits"): the defaults, and the most a declaration or FIRE_GENERATOR_* may ask for */
#define GX_DEFAULT_TIMEOUT 60     /* s, wall clock (and the CPU) */
#define GX_DEFAULT_MEMORY 1024    /* MB of address space (RLIMIT_AS, RLIMIT_DATA; a job object on Windows) */
#define GX_DEFAULT_OUTPUT 64      /* MB of stdout and stderr together */
#define GX_MOST_TIMEOUT 3600
#define GX_MOST_MEMORY 65536
#define GX_MOST_OUTPUT 4096

static bool gxIEq(const char* a, const char* b) {
    for (;; a++, b++) {
        int x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return false;
        if (!x) return true;
    }
}
static const FjValue* gxProp(const FjValue* o, const char* name) {
    int i;
    if (!o || o->kind != FJK_OBJECT) return NULL;
    for (i = o->names->count - 1; i >= 0; i--) if (gxIEq((const char*)o->names->items[i], name)) return (const FjValue*)o->items->items[i];
    return NULL;
}
static const char* gxStr(const FjValue* o, const char* name) { const FjValue* v = gxProp(o, name); return v && v->kind == FJK_STRING ? v->text : NULL; }
static bool gxBlank(const char* s) { if (!s) return true; for (; *s; s++) if (*s != ' ' && *s != '\t') return false; return true; }
/* "Fsm.Generator": names of letters, digits and '_' (not starting with a digit), joined by dots */
static bool gxIsClassName(const char* s) {
    const char* p = s;
    if (!s || !*s) return false;
    for (;;) {
        if (!(isalpha((unsigned char)*p) || *p == '_')) return false;
        p++;
        while (isalnum((unsigned char)*p) || *p == '_') p++;
        if (!*p) return true;
        if (*p != '.') return false;
        p++;
    }
}
/* a file name matches a pattern: `*` any run of characters, `?` one, without regard to case (ASCII) */
static bool gxGlob(const char* p, const char* s) {
    for (; *p; p++, s++) {
        if (*p == '*') {
            const char* at;
            for (at = s;; at++) { if (gxGlob(p + 1, at)) return true; if (!*at) return false; }
        }
        if (!*s) return false;
        if (*p != '?' && tolower((unsigned char)*p) != tolower((unsigned char)*s)) return false;
    }
    return !*s;
}
static const char* gxFileNameOf(const char* path) {
    const char* last = path;
    const char* p;
    for (p = path; *p; p++) if (*p == '/' || *p == '\\') last = p + 1;
    return last;
}
static bool gxDeclTakes(const GxDecl* d, const char* path) {
    const char* name = gxFileNameOf(path);
    int i;
    for (i = 0; i < d->files->count; i++) if (gxGlob((const char*)d->files->items[i], name)) return true;
    return false;
}

/* the declarations of `generators` (an array; NULL: none); `problems` (or NULL) gets what is wrong - an entry that is wrong is left out */
static FcList* gxParseDecls(FcCtx* c, const FjValue* v, const char* where, FcList* problems) {
    FcList* out = fcListNew(c);
    int i, k;
    if (!v || v->kind == FJK_NULL) return out;
    if (v->kind != FJK_ARRAY) { if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s'generators' must be a list of declarations.", where)); return out; }
    for (i = 0; i < v->items->count; i++) {
        const FjValue* e = (const FjValue*)v->items->items[i];
        const char* at = fcFmt(c, "%sgenerators[%d]: ", where, i);
        GxDecl* d;
        const FjValue* files;
        const char* output;
        bool ok = true;
        if (e->kind != FJK_OBJECT) { if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%sa declaration is an object ({\"files\": [...], \"class\": \"...\"}).", at)); continue; }
        d = (GxDecl*)fcAlloc(c, sizeof *d);
        d->className = gxStr(e, "class");
        d->files = fcListNew(c);
        d->extension = gxStr(e, "extension");
        d->title = gxStr(e, "title");
        d->import = gxStr(e, "import");
        output = gxStr(e, "output");
        if (!gxIsClassName(d->className)) { if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s'class' must name the class of the generator ('Fsm.Generator').", at)); ok = false; }
        files = gxProp(e, "files");
        if (files && files->kind == FJK_ARRAY)
            for (k = 0; k < files->items->count; k++) {
                const FjValue* f = (const FjValue*)files->items->items[k];
                if (f->kind != FJK_STRING || gxBlank(f->text) || strchr(f->text, '/') || strchr(f->text, '\\')) {
                    if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%sa pattern of 'files' is a file name with * and ? ('*.fsm').", at));
                    ok = false;
                } else fcListAdd(c, d->files, (void*)f->text);
            }
        if (d->files->count == 0) { if (problems && ok) fcListAdd(c, problems, (void*)fcFmt(c, "%s'files' needs at least one pattern ('*.fsm').", at)); ok = false; }
        if (output && !gxIEq(output, "source") && !gxIEq(output, "resource")) { if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s'output' is '%s' (source or resource).", at, output)); ok = false; }
        d->resource = output && gxIEq(output, "resource");
        if (d->extension && d->extension[0] != '.') { if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s'extension' starts with a dot ('.f3d').", at)); ok = false; }
        if (d->import && !gxIsClassName(d->import)) { if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s'import' is not an import name.", at)); ok = false; }
        d->options = gxProp(e, "options");
        if (d->options && d->options->kind == FJK_NULL) d->options = NULL;
        if (d->options) {
            if (d->options->kind != FJK_OBJECT) { if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s'options' is an object of texts, numbers and true/false.", at)); ok = false; }
            else for (k = 0; k < d->options->items->count; k++) {
                FjKind kind = ((const FjValue*)d->options->items->items[k])->kind;
                if (kind == FJK_OBJECT || kind == FJK_ARRAY || kind == FJK_NULL) {
                    if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe option '%s' is a text, a number or true/false.", at, (const char*)d->options->names->items[k]));
                    ok = false;
                }
            }
        }
        {   /* "limits": whole numbers up to the most a declaration may ask for */
            const FjValue* limits = gxProp(e, "limits");
            static const char* const names[] = { "timeout", "memory", "output" };
            static const int most[] = { GX_MOST_TIMEOUT, GX_MOST_MEMORY, GX_MOST_OUTPUT };
            int* into[3];
            into[0] = &d->timeout; into[1] = &d->memory; into[2] = &d->output;
            if (limits && limits->kind != FJK_NULL && limits->kind != FJK_OBJECT) {
                if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s'limits' is an object ({\"timeout\": 60, \"memory\": 1024, \"output\": 64}).", at));
                ok = false;
            } else if (limits && limits->kind == FJK_OBJECT)
                for (k = 0; k < 3; k++) {
                    const FjValue* v = gxProp(limits, names[k]);
                    double x;
                    if (!v || v->kind == FJK_NULL) continue;
                    x = v->kind == FJK_NUMBER && v->text[0] && strspn(v->text, "0123456789") == strlen(v->text) && strlen(v->text) < 10 ? strtod(v->text, NULL) : -1;
                    if (x < 1 || x > most[k] || x != (double)(int)x) {
                        if (problems) fcListAdd(c, problems, (void*)fcFmt(c, "%s'limits.%s' is a whole number from 1 to %d%s.", at, names[k], most[k], k == 0 ? " (seconds)" : " (MB)"));
                        ok = false;
                    } else *into[k] = (int)x;
                }
        }
        for (k = 0; k < out->count && ok; k++) {
            const GxDecl* o = (const GxDecl*)out->items[k];
            int a, b;
            for (a = 0; a < o->files->count; a++) for (b = 0; b < d->files->count; b++)
                if (gxIEq((const char*)o->files->items[a], (const char*)d->files->items[b]) && problems)
                    fcListAdd(c, problems, (void*)fcFmt(c, "%sthe pattern '%s' is taken by '%s' already.", at, (const char*)d->files->items[b], o->className));
        }
        if (ok) fcListAdd(c, out, d);
    }
    return out;
}
/* an option as text (a number as written, true/false) */
static const char* gxOptionText(const FjValue* v) {
    switch (v->kind) {
        case FJK_STRING: case FJK_NUMBER: return v->text;
        case FJK_TRUE: return "true";
        case FJK_FALSE: return "false";
        default: return "";
    }
}

/* ---- `spark`: what spark reads without loading code (docs/ROADMAP_IDE.md "Beschreibung und Auffinden") ---- */
typedef bool (*GxExists)(void* state, const char* path);
static void gxSparkList(FcCtx* c, const FjValue* spark, const char* name, const char* const* required, const char* idKey, FcList* problems, void (*more)(FcCtx*, const FjValue*, const char*, FcList*, GxExists, void*), GxExists exists, void* state) {
    const FjValue* v = gxProp(spark, name);
    FcDict* ids = fcDictNew(c, FC_KEY_STR);
    int i, k;
    if (!v || v->kind == FJK_NULL) return;
    if (v->kind != FJK_ARRAY) { fcListAdd(c, problems, (void*)fcFmt(c, "spark.%s must be a list.", name)); return; }
    for (i = 0; i < v->items->count; i++) {
        const FjValue* e = (const FjValue*)v->items->items[i];
        const char* at = fcFmt(c, "spark.%s[%d]: ", name, i);
        if (e->kind != FJK_OBJECT) { fcListAdd(c, problems, (void*)fcFmt(c, "%san entry is an object.", at)); continue; }
        for (k = 0; required[k]; k++) if (gxBlank(gxStr(e, required[k]))) fcListAdd(c, problems, (void*)fcFmt(c, "%s'%s' is missing.", at, required[k]));
        if (idKey && !gxBlank(gxStr(e, idKey)) && !fcSetAdd(ids, fcAsciiLower(c, gxStr(e, idKey)))) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe id '%s' is used twice.", at, gxStr(e, idKey)));
        if (more) more(c, e, at, problems, exists, state);
    }
}
static void gxSparkEditor(FcCtx* c, const FjValue* e, const char* at, FcList* problems, GxExists exists, void* state) {
    const FjValue* files = gxProp(e, "files");
    const char* priority = gxStr(e, "priority");
    int k;
    (void)exists; (void)state;
    if (!gxBlank(gxStr(e, "class")) && !gxIsClassName(gxStr(e, "class"))) fcListAdd(c, problems, (void*)fcFmt(c, "%s'class' must name a class ('Pixel.EditorFactory').", at));
    if (!files || files->kind != FJK_ARRAY || files->items->count == 0) fcListAdd(c, problems, (void*)fcFmt(c, "%s'files' needs at least one pattern ('*.png').", at));
    else for (k = 0; k < files->items->count; k++) if (((const FjValue*)files->items->items[k])->kind != FJK_STRING) fcListAdd(c, problems, (void*)fcFmt(c, "%sa pattern of 'files' is a text.", at));
    if (priority && !gxIEq(priority, "default") && !gxIEq(priority, "option")) fcListAdd(c, problems, (void*)fcFmt(c, "%s'priority' is '%s' (default or option).", at, priority));
}
static void gxSparkNewFile(FcCtx* c, const FjValue* e, const char* at, FcList* problems, GxExists exists, void* state) {
    const char* t = gxStr(e, "template");
    if (t && (t[0] == '/' || strstr(t, ".."))) fcListAdd(c, problems, (void*)fcFmt(c, "%s'template' is a path in the package ('templates/image.png').", at));
    else if (t && exists && !exists(state, t)) fcListAdd(c, problems, (void*)fcFmt(c, "%sthe template '%s' does not exist.", at, t));
}
static void gxSparkSetting(FcCtx* c, const FjValue* e, const char* at, FcList* problems, GxExists exists, void* state) {
    static const char* const types[] = { "bool", "int", "float", "string", "choice", NULL };
    const char* type = gxStr(e, "type");
    const FjValue* def = gxProp(e, "default");
    int k;
    bool known = false;
    (void)exists; (void)state;
    if (!type) return;
    for (k = 0; types[k]; k++) if (gxIEq(type, types[k])) known = true;
    if (!known) { fcListAdd(c, problems, (void*)fcFmt(c, "%s'type' is '%s' (bool, int, float, string or choice).", at, type)); return; }
    if (gxIEq(type, "choice")) {
        const FjValue* ch = gxProp(e, "choices");
        if (!ch || ch->kind != FJK_ARRAY || ch->items->count == 0) fcListAdd(c, problems, (void*)fcFmt(c, "%sa choice needs 'choices'.", at));
    }
    if (def && def->kind != FJK_NULL) {
        bool fits = gxIEq(type, "bool") ? (def->kind == FJK_TRUE || def->kind == FJK_FALSE)
                  : gxIEq(type, "int") || gxIEq(type, "float") ? def->kind == FJK_NUMBER : def->kind == FJK_STRING;
        if (fits && gxIEq(type, "int") && (strchr(def->text, '.') || strchr(def->text, 'e') || strchr(def->text, 'E'))) fits = false;
        if (!fits) fcListAdd(c, problems, (void*)fcFmt(c, "%s'default' is no %s.", at, type));
    }
}
/* the problems of `spark` (NULL: none); `exists` (or NULL: not checked) says whether a file of the package exists */
static void gxSparkValidate(FcCtx* c, const FjValue* spark, FcList* problems, GxExists exists, void* state) {
    static const char* const editor[] = { "id", "class", NULL };
    static const char* const command[] = { "id", "title", NULL };
    static const char* const newFile[] = { "title", "template", NULL };
    static const char* const setting[] = { "id", "type", "title", NULL };
    const char* api;
    const FjValue* g;
    const char* p;
    if (!spark || spark->kind == FJK_NULL) return;
    if (spark->kind != FJK_OBJECT) { fcListAdd(c, problems, (void*)"'spark' must be an object ({\"api\": \"1\", \"editors\": [...], ...})."); return; }
    api = gxStr(spark, "api");
    if (!api) fcListAdd(c, problems, (void*)"spark.api is missing (the main version of spark.api the extension is written against: \"1\").");
    else {
        /* "1" (the main version) or "1.2" (with the revision it needs - docs/spark/API.md) */
        for (p = api; *p && isdigit((unsigned char)*p); p++) {}
        if (*p == '.' && p > api && isdigit((unsigned char)p[1])) for (p++; *p && isdigit((unsigned char)*p); p++) {}
        if (!*api || *p) fcListAdd(c, problems, (void*)fcFmt(c, "spark.api is '%s' (a main version: \"1\").", api));
    }
    gxSparkList(c, spark, "editors", editor, "id", problems, gxSparkEditor, exists, state);
    gxSparkList(c, spark, "commands", command, "id", problems, NULL, exists, state);
    gxSparkList(c, spark, "newFiles", newFile, NULL, problems, gxSparkNewFile, exists, state);
    gxSparkList(c, spark, "settings", setting, "id", problems, gxSparkSetting, exists, state);
    g = gxProp(spark, "generators");
    if (g && g->kind == FJK_ARRAY && g->items->count > 0) fcListAdd(c, problems, (void*)"spark.generators is not read: declare the generators at the top level ('generators'), forge runs them.");
}

