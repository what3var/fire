/* native/forge/diag.c - the diagnostics: the line a diagnostic is printed as, the collector of warnings, the code of a message (from the catalogue
 * native/tables/errors.def) and the diagnostics of an error that ended a step (fcDiagnosticsOf). */

typedef struct FcCatalogSource { const char* code; FcArea area; const char* text; } FcCatalogSource;
static const FcCatalogSource fcCatalogSource[] = {
#define FIRE_ERROR(code, area, text) { #code, FC_AREA_##area, text },
#include "../tables/errors.def"
#undef FIRE_ERROR
};

/* The entries of the catalogue (not the general codes of the areas and the three of the native build, which stand first in it),
 * "the most specific first" - ordered by the length of their fixed text, longest first, stable */
static void fcCatalogMake(FcCtx* c) {
    int n = (int)(sizeof fcCatalogSource / sizeof fcCatalogSource[0]), i, k, first = 0;
    /* (the first ten lines: E1000 ... E7000 and E7001 ... E7003) */
    while (first < n && first < 10) first++;
    c->catalog = (FcCatalogEntry*)fcAlloc(c, sizeof(FcCatalogEntry) * (size_t)(n - first));
    c->catalogCount = 0;
    for (i = first; i < n; i++) {
        FcCatalogEntry* e = &c->catalog[c->catalogCount++];
        const char* t = fcCatalogSource[i].text;
        const char* p;
        int parts = 1;
        for (p = t; (p = strstr(p, "{*}")) != NULL; p += 3) parts++;
        e->code = fcCatalogSource[i].code;
        e->area = fcCatalogSource[i].area;
        e->partCount = parts;
        e->parts = (const char**)fcAlloc(c, sizeof(char*) * (size_t)parts);
        e->literalLength = 0;
        for (k = 0, p = t; k < parts; k++) {
            const char* end = strstr(p, "{*}");
            size_t len = end ? (size_t)(end - p) : strlen(p);
            e->parts[k] = fcStrN(c, p, len);
            e->literalLength += fc8Units(e->parts[k]);
            p = end ? end + 3 : p + len;
        }
    }
    /* a stable sort (insertion: OrderByDescending keeps the order of equal ones) */
    for (i = 1; i < c->catalogCount; i++) {
        FcCatalogEntry e = c->catalog[i];
        for (k = i - 1; k >= 0 && c->catalog[k].literalLength < e.literalLength; k--) c->catalog[k + 1] = c->catalog[k];
        c->catalog[k + 1] = e;
    }
}

/* `^part0.+?part1.+?...partN$` (Singleline): every {*} stands for one character or more */
static bool fcMatchParts(const char* text, const char** parts, int count, int at) {
    size_t len = strlen(parts[at]);
    const char* p;
    if (at == count - 1) {
        size_t n = strlen(text);
        return n >= len + 1 && strcmp(text + n - len, parts[at]) == 0;
    }
    for (p = text + 1; *p; p++)
        if (strncmp(p, parts[at], len) == 0 && fcMatchParts(p + len, parts, count, at + 1)) return true;
    return false;
}
static bool fcCatalogMatches(const FcCatalogEntry* e, const char* text) {
    size_t len = strlen(e->parts[0]);
    if (e->partCount == 1) return strcmp(text, e->parts[0]) == 0;
    if (strncmp(text, e->parts[0], len) != 0) return false;
    return fcMatchParts(text + len, e->parts, e->partCount, 1);
}

static const char* fcGeneralCode(FcArea area) {
    switch (area) {
        case FC_AREA_LEXER: return "E1000";
        case FC_AREA_PREPROCESSOR: return "E2000";
        case FC_AREA_PARSER: return "E3000";
        case FC_AREA_RESOLVER: return "E4000";
        case FC_AREA_COMPILER: return "E5000";
        case FC_AREA_LINKER: return "E6000";
        default: return "E7000";
    }
}

const char* fcCodeOf(FcCtx* c, FcArea area, const char* rawMessage) {
    int i;
    if (fcEndsWith(rawMessage, FC_KEYWORD_HINT_TAIL)) {
        const char* hint = NULL;
        const char* p;
        for (p = rawMessage; (p = strstr(p, " ('")) != NULL; p++) hint = p;
        if (hint && hint > rawMessage) rawMessage = fcStrN(c, rawMessage, (size_t)(hint - rawMessage));
    }
    if (!c->catalog) fcCatalogMake(c);
    for (i = 0; i < c->catalogCount; i++)
        if (c->catalog[i].area == area && fcCatalogMatches(&c->catalog[i], rawMessage)) return c->catalog[i].code;
    return fcGeneralCode(area);
}

void fcDiagLogLine(FcBuf* out, const FcDiagnostic* d) {
    const char* kind = d->severity == FC_SEV_ERROR ? "error" : "warning";
    FcBuf b = {0};
    fcBufStr(&b, "");
    if (d->file == NULL) {
        fcBufStr(&b, kind);
        if (d->code[0]) { fcBufChar(&b, ' '); fcBufStr(&b, d->code); }
        fcBufStr(&b, ": ");
        fcBufStr(&b, d->message);
        if (d->line > 0) fcBufFmt(&b, " (line %d)", d->line);
    } else {
        fcBufStr(&b, d->file);
        if (d->line > 0 && d->showColumn && d->column > 0) fcBufFmt(&b, "(%d,%d)", d->line, d->column);
        else if (d->line > 0) fcBufFmt(&b, "(%d)", d->line);
        fcBufStr(&b, ": ");
        fcBufStr(&b, kind);
        if (d->code[0]) { fcBufChar(&b, ' '); fcBufStr(&b, d->code); }
        fcBufStr(&b, ": ");
        fcBufStr(&b, d->message);
    }
    fcOut8(out, b.p);
    fcBufChar(out, '\n');
    fcBufFree(&b);
}

static FcDiagnostic* fcDiagNew(FcCtx* c, int line, const char* message, FcSeverity severity, const char* code, const char* file, int column) {
    FcDiagnostic* d = (FcDiagnostic*)fcAlloc(c, sizeof *d);
    d->line = line; d->message = message; d->severity = severity; d->code = code; d->file = file; d->column = column; d->showColumn = false; d->origin = 0; d->muted = false;
    return d;
}

static bool fcSameText(const char* a, const char* b) { return a == b || (a && b && strcmp(a, b) == 0); }

/* The hooks of a build that reports (`forge-c build|publish|bytecode --report json`, tools/report.c): each
 * diagnostic as it is collected, each step of the build as it begins; NULL: no report. phase: BuildPhase (0 compile-fire, 1 package-natives, 2 generate-c,
 * 3 compile-c, 4 link, 5 flash, 6 pack) */
static void (*fcOnReport)(const FcDiagnostic* d);
static void (*fcMonitorStepHook)(int phase, const char* text, int done, int total);
static void fcMonitorStep(int phase, const char* text, int done, int total) { if (fcMonitorStepHook) fcMonitorStepHook(phase, text, done, total); }
/* (compilers run side by side: the steps come from their threads, one at a time - a build is not cancelled in the middle of such a step) */
static bool fcMonitorThreads;
/* The steps of a build without a report: a line each on the error output (the log and the result go to stdout at the end) */
static void fcMonitorConsole(int phase, const char* text, int done, int total) {
    static char last[512];
    (void)phase; (void)done; (void)total;
    if (!text || !*text || strcmp(last, text) == 0) return;
    snprintf(last, sizeof last, "%s", text);
    fprintf(stderr, "%s\n", text);
    fflush(stderr);
}
/* Long work without a build window - the standard packages installed, the library of graphics and windows built.
 * fcBgBegin/fcBgEnd keep what runs; every change calls fcBgChanged with the work begun last (NULL: nothing runs any more) - the report writes it as the event
 * "background", a forge-c with FIRE_PROGRESS_LINES as a line "##fire-progress <done> <total> <text>" on its error output. One thread does this work. */
typedef struct FcBgItem { long id; char* text; int done, total; } FcBgItem;
#define FC_BG_MAX 16
static FcBgItem fcBgItems[FC_BG_MAX];
static int fcBgCount;
static long fcBgNext;
static void (*fcBgChanged)(const FcBgItem* latest);
static void fcBgRaise(void) { if (fcBgChanged) fcBgChanged(fcBgCount > 0 ? &fcBgItems[fcBgCount - 1] : NULL); }
static long fcBgBegin(const char* text, int done, int total) {
    long id = ++fcBgNext;
    if (fcBgCount < FC_BG_MAX) {
        FcBgItem* item = &fcBgItems[fcBgCount++];
        item->id = id; item->text = strdup(text); item->done = done; item->total = total;
        if (!item->text) fbOutOfMemory();
    }
    fcBgRaise();
    return id;
}
static void fcBgEnd(long id) {
    int i;
    for (i = 0; i < fcBgCount; i++)
        if (fcBgItems[i].id == id) {
            free(fcBgItems[i].text);
            memmove(&fcBgItems[i], &fcBgItems[i + 1], sizeof fcBgItems[0] * (size_t)(fcBgCount - i - 1));
            fcBgCount--;
            break;
        }
    fcBgRaise();
}
/* The line that says what runs now, on the error output */
static void fcBgWriteLine(const FcBgItem* latest) {
    if (!latest) fputs("##fire-progress\n", stderr);
    else {
        const char* p;
        fprintf(stderr, "##fire-progress %d %d ", latest->done, latest->total);
        for (p = latest->text; *p; p++) fputc(*p == '\n' || *p == '\r' ? ' ' : *p, stderr);
        fputc('\n', stderr);
    }
    fflush(stderr);
}

/* ---- warnings switched off: `#nowarn TC022, E6004` in a source file, `"noWarn": [...]` in the settings of a project (docs/tools/warnings.md) ----
 * The codes of the warnings of forge, beside W0 ... W99999 (`warn 204: "..."`): what a source may name. A code that is only ever an error is not in it.
 * Whoever makes a new warning (typechecker1.c Report, fcDiagNew/fcDiagAt with FC_SEV_WARNING, markupmodel.c fmDiagWarn) adds its code here. */
static const char* const fcWarningCodes[] = {
    "TC001", "TC002", "TC003", "TC004", "TC005", "TC006", "TC007", "TC009", "TC010", "TC013", "TC014", "TC018", "TC019", "TC020", "TC021", "TC022", "TC023",
    "TC024", "TC031", "TC032", "TC034", "TC035", "TC036", "TC037", "TC043", "TC044", "TC053", "TC058", "TC059", "TC062", "TC072", "TC073", "TC074",
    "E2025", "E6004", "E8053", "E8056", "GEN",
};
static bool fcIsWarningCode(const char* code) {
    size_t i;
    if (code[0] == 'W') {
        for (i = 1; code[i]; i++) if (code[i] < '0' || code[i] > '9') return false;
        return i > 1 && i <= 6 && (i == 2 || code[1] != '0');
    }
    for (i = 0; i < sizeof fcWarningCodes / sizeof fcWarningCodes[0]; i++) if (strcmp(fcWarningCodes[i], code) == 0) return true;
    return false;
}
/* a code as it is written (any case) as forge writes it */
static const char* fcWarningCodeOf(FcCtx* c, const char* text) {
    char* d = (char*)fcStr(c, text);
    char* p;
    for (p = d; *p; p++) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 'a' + 'A');
    return d;
}
static bool fcNoWarnHas(const FcList* codes, const char* code) {
    int i;
    if (!codes || !code) return false;
    for (i = 0; i < codes->count; i++) {
        const char* a = (const char*)codes->items[i];
        const char* b = code;
        if (!a) continue;
        while (*a && (*a >= 'a' && *a <= 'z' ? *a - 'a' + 'A' : *a) == *b) { a++; b++; }
        if (!*a && !*b) return true;
    }
    return false;
}
static bool fcMutedAt(const FcCtx* c, int source, int line, const char* code);   /* (preprocessor.c) */
static void fcHoldWarning(FcCtx* c, FcDiagnostic* d);                            /* (preprocessor.c) */

/* The same message for the same place once */
static void fcCollect(FcCtx* c, FcDiagnostic* d) {
    int i;
    if (d->severity == FC_SEV_WARNING) {
        if (d->muted || fcNoWarnHas(c->noWarnNow, d->code)) return;
        if (c->heldWarnings) { fcHoldWarning(c, d); return; }
    }
    for (i = 0; i < c->diags->count; i++) {
        FcDiagnostic* o = (FcDiagnostic*)c->diags->items[i];
        if (o->line == d->line && o->severity == d->severity && o->column == d->column && fcSameText(o->message, d->message)
            && fcSameText(o->code, d->code) && fcSameText(o->file, d->file)) return;
    }
    fcListAdd(c, c->diags, d);
    if (fcOnReport) fcOnReport(d);
}

/* a diagnostic at line `line` of source `source` (the text after the preprocessor): the line of its file, an included file's path (preprocessor.c) */
static int fcLineOrigin(const FcCtx* c, int source, int line, int* src, const char** file);
static FcDiagnostic* fcDiagAt(FcCtx* c, int source, int line, const char* message, FcSeverity severity, const char* code, const char* file, int column) {
    const char* included;
    int at = fcLineOrigin(c, source, line, NULL, &included);
    FcDiagnostic* d = fcDiagNew(c, at, message, severity, code, included ? included : file, column);
    d->origin = source >= 0 ? source + 1 : 0;
    d->muted = severity == FC_SEV_WARNING && fcMutedAt(c, source, line, code);
    return d;
}
static void fcWarnAt(FcCtx* c, int id, const char* message, int source, int line, const char* file) {
    if (!c->collecting) return;
    fcCollect(c, fcDiagAt(c, source, line, message, FC_SEV_WARNING, fcFmt(c, "W%d", id), file, 0));
}

void fcDeclare(FcCtx* c, FcDeclaredWarning* w) {
    if (c->collecting) fcListAdd(c, c->declared, w);
}

/* The diagnostics of an exception of the compiler */
FcList* fcDiagnosticsOf(FcCtx* c, const FcError* e, const char* file) {
    FcList* r = fcListNew(c);
    switch (e->kind) {
        case FC_ERR_PARSE:
            fcListAdd(c, r, fcDiagAt(c, e->source, e->line, e->message, FC_SEV_ERROR, fcCodeOf(c, FC_AREA_PARSER, e->message), e->file ? e->file : file, e->column));
            break;
        case FC_ERR_LEX:
            fcListAdd(c, r, fcDiagAt(c, e->source, e->line, e->message, FC_SEV_ERROR, fcCodeOf(c, FC_AREA_LEXER, e->message), file, e->column));
            break;
        case FC_ERR_PRE: {
            /* the line: the first `(line n)` of the message, 1 without one */
            int line = 1;
            const char* p = e->message;
            while ((p = strstr(p, "(line ")) != NULL) {
                const char* q = p + 6;
                long n = 0;
                if (isdigit((unsigned char)*q)) {
                    while (isdigit((unsigned char)*q)) n = n * 10 + (*q++ - '0');
                    if (*q == ')') { line = (int)n; break; }
                }
                p++;
            }
            /* (a file of its own: the input of a generator of a package, tools/generate.c - its line) */
            fcListAdd(c, r, fcDiagNew(c, line, e->message, FC_SEV_ERROR, fcCodeOf(c, FC_AREA_PREPROCESSOR, e->message), e->file ? e->file : file, 0));
            break;
        }
        case FC_ERR_RESOLVE: {
            /* ResolverException: every error it carries (one thrown on its own: itself) */
            int i;
            if (e->list) for (i = 0; i < e->list->count; i++) {
                const FcError* x = (const FcError*)e->list->items[i];
                fcListAdd(c, r, fcDiagAt(c, x->source, x->line, x->message, FC_SEV_ERROR, fcCodeOf(c, FC_AREA_RESOLVER, x->message), file, 0));
            }
            else fcListAdd(c, r, fcDiagAt(c, e->source, e->line, e->message, FC_SEV_ERROR, fcCodeOf(c, FC_AREA_RESOLVER, e->message), file, 0));
            break;
        }
        case FC_ERR_TYPECHECK: {
            int i;
            for (i = 0; i < e->list->count; i++) {
                FcDiagnostic* d = (FcDiagnostic*)fcAlloc(c, sizeof *d);
                *d = *(const FcDiagnostic*)e->list->items[i];
                if (!d->file) d->file = file;
                fcListAdd(c, r, d);
            }
            break;
        }
        case FC_ERR_LINKER:
        case FC_ERR_PROJECT:    /* (of a project, of a package: the message, area Linker) */
        case FC_ERR_PACKAGE:
            fcListAdd(c, r, fcDiagNew(c, 1, e->message, FC_SEV_ERROR, fcCodeOf(c, FC_AREA_LINKER, e->message), file, 0));
            break;
        case FC_ERR_COMPILE: {
            /* CompilerException: every error it carries */
            int i;
            if (e->list) for (i = 0; i < e->list->count; i++) {
                const FcError* x = (const FcError*)e->list->items[i];
                fcListAdd(c, r, fcDiagAt(c, x->source, x->line, x->message, FC_SEV_ERROR, fcCodeOf(c, FC_AREA_COMPILER, x->message), file, 0));
            }
            else fcListAdd(c, r, fcDiagAt(c, e->source, e->line, e->message, FC_SEV_ERROR, fcCodeOf(c, FC_AREA_COMPILER, e->message), file, 0));
            break;
        }
        default:
            fcListAdd(c, r, fcDiagNew(c, 1, fcFmt(c, "internal: %s", e->message ? e->message : "?"), FC_SEV_ERROR, "E9999", file, 0));
            break;
    }
    return r;
}
