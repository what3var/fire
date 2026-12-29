/* native/forge/preprocessor.c - the preprocessor: the directives of a source and what they do. The default set is `#include` and the directives
 * of the linker with their numbers of parameters, without their effects (the linker registers its own); the resources of `new Resource("path")`, when the
 * context collects them. A markup file included with `#include` (.fxml, .biscuit, .fdata) is the script its generator makes. */

/* The line map (FORGE_C.md "Zeilen nach #include"): `#include` inserts the text of a file, so the lines the lexer and the parser count are those of the text
 * after the preprocessor. For each of them the map says where it comes from - the source's own file (slot 0) or an included file (slot k: files[k - 1]) -
 * and its line there; diagnostics, the line tables of the bytecode (and so `.fbc`, stack traces, the debugger, `#line` of a native build) report that place.
 * The lines of a generated script (an `#include`d `.fxml`, `.biscuit`, `.fdata`, a generator of a package) have no lines of their own: they are the line
 * of the `#include`. NULL: no `#include` inserted anything - every line is its own. */
typedef struct FcIncludedFile {
    const char* path;          /* full path */
    int includer;              /* the index of the source it is included into (set by fcParseMultiple) */
    FcList* noWarn;            /* the codes of its `#nowarn` lines (NULL: none) */
} FcIncludedFile;
typedef struct FcLineMap {
    int count;
    int* slot;                 /* by line - 1 */
    int* line;
    FcList* files;             /* FcIncludedFile*, slot k is files[k - 1] */
    int firstIncluded;         /* the index of files[0] in FcCtx.lineIncluded (fcParseMultiple) */
} FcLineMap;

typedef struct FcProcessed {
    const uint16_t* source;
    int length;
    FcLineMap* lines;         /* NULL: the lines are the source's own */
    FcList* markups;          /* fc8, in pairs: the class a markup file generated (with its namespace), the full path of the file; NULL: none */
    FcList* usings;           /* fc8 */
    FcList* importNamespaces; /* fc8 */
    const char* name;
    FcList* noWarn;           /* the codes of the `#nowarn` lines of the file itself (an included file: FcIncludedFile.noWarn); NULL: none */
    FcList* projectNoWarn;    /* settings.noWarn of its project (FcCtx.noWarnNow when it was preprocessed): for the source and what it includes; NULL: none */
    FcList* noWarnProblems;   /* FcNoWarnProblem*: what its `#nowarn` lines name and no warning has (reported by fcParseMultiple); NULL: none */
    /* set by the linker */
    bool notSerializable;
    const char* module;
    const char* qualify;
} FcProcessed;

typedef struct FcNoWarnProblem { int line; /* of the text after the preprocessor */ const char* message; } FcNoWarnProblem;
typedef struct FcHeldWarning { int slot; FcDiagnostic* d; } FcHeldWarning;

typedef struct FcPreprocessor {
    FcCtx* ctx;
    FcList* includeChain;     /* full paths */
    FcList* usings;
    FcList* importNamespaces;
    FcList* alreadyIncluded;  /* full paths (case-insensitive) */
    /* the line map (FcLineMap): where each line written to the output comes from */
    int* mapSlot; int* mapLine; int mapCount, mapCap;
    FcList* mapFiles;         /* FcIncludedFile* */
    FcList* markups;          /* (FcProcessed.markups) */
    int slot;                 /* the file being read: 0 the source, k: mapFiles[k - 1] */
    int genDepth, genSlot, genLine;   /* in a generated script: every line is the `#include` line (genSlot, genLine) */
    bool mapped;              /* an `#include` wrote lines */
    const uint16_t* hereText; int hereLen;   /* the text being read (the file that holds the `#include`): the markup it includes is bound against the classes declared in it */
    FcList* noWarn;           /* `#nowarn` of the source itself (slot 0) */
    FcList* noWarnProblems;   /* FcNoWarnProblem* */
    FcList* held;             /* FcHeldWarning* (FcCtx.heldWarnings) */
} FcPreprocessor;

/* one line written to the output: line `line` of the file being read (1-based) */
static void fcPreLine(FcPreprocessor* pp, FcU16* out, int line) {
    fcU16Unit(out, '\n');
    if (pp->mapCount == pp->mapCap) {
        pp->mapCap = pp->mapCap ? pp->mapCap * 2 : 256;
        pp->mapSlot = (int*)realloc(pp->mapSlot, sizeof(int) * (size_t)pp->mapCap);
        pp->mapLine = (int*)realloc(pp->mapLine, sizeof(int) * (size_t)pp->mapCap);
        if (!pp->mapSlot || !pp->mapLine) fbOutOfMemory();
    }
    pp->mapSlot[pp->mapCount] = pp->genDepth ? pp->genSlot : pp->slot;
    pp->mapLine[pp->mapCount] = pp->genDepth ? pp->genLine : line;
    pp->mapCount++;
}

/* the directives (`include` has its handler here, the others go to the linker) with the number of
 * parameters (the dumps take them without effects) - the line of each disappears */
typedef struct FcDirectiveDef { const char* name; int paramCount; } FcDirectiveDef;
static const FcDirectiveDef fcDirectives[] = {
    {"import", 1}, {"include", 1}, {"name", 1}, {"codename", 1}, {"author", 1}, {"comments", 1}, {"description", 1}, {"icon", 1}, {"debug", 0},
    {"performance", 0}, {"floatwidth", 1}, {"noconsole", 0}, {"version", 1}, {"fileversion", 1}, {"intwidth", 1}, {"arraywidth", 1},
};

static bool fcAsciiIEq(const char* a, const char* b) {
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return false;
    }
    return *a == *b;
}
static bool fcListHasIStr(const FcList* l, const char* s) {
    int i;
    for (i = 0; i < l->count; i++) if (fcAsciiIEq((const char*)l->items[i], s)) return true;
    return false;
}

/* `^\s*#([A-Za-z_][A-Za-z0-9_]*)(?:[ \t]+(.*))?\s*$`: false when the line is no directive */
static bool fcDirectiveLine(FcCtx* c, FcSlice line, const char** name, FcSlice* argument, bool* hasArgument) {
    int i = 0, start;
    while (i < line.n && fcIsWhiteSpace(line.p[i])) i++;
    if (i >= line.n || line.p[i] != '#') return false;
    i++;
    if (i >= line.n || !fcIsNameStart(line.p[i])) return false;
    start = i;
    while (i < line.n && fcIsNamePart(line.p[i])) i++;
    *name = fc8FromU16(c, line.p + start, i - start);
    *hasArgument = false;
    argument->p = line.p + line.n;
    argument->n = 0;
    if (i < line.n && (line.p[i] == ' ' || line.p[i] == '\t')) {
        while (i < line.n && (line.p[i] == ' ' || line.p[i] == '\t')) i++;
        *hasArgument = true;
        argument->p = line.p + i;
        argument->n = line.n - i;
        return true;
    }
    for (; i < line.n; i++) if (!fcIsWhiteSpace(line.p[i])) return false;
    return true;
}

/* the file whose text the preprocessor reads: 0 the source, k an included file (a generated script: the file that includes it) */
static int fcPreSlot(const FcPreprocessor* pp) { return pp->genDepth ? pp->genSlot : pp->slot; }
/* `#nowarn TC022, E6004`: the codes, separated by commas or blanks (a `//` comment ends them), for the whole file it stands in. What no warning has as
 * its code - a typo, the code of an error - is the warning E2025, never an error. */
static void fcNoWarnProblem(FcPreprocessor* pp, const char* message) {
    FcCtx* c = pp->ctx;
    FcNoWarnProblem* x = (FcNoWarnProblem*)fcAlloc(c, sizeof *x);
    x->line = pp->mapCount + 1;
    x->message = message;
    if (!pp->noWarnProblems) pp->noWarnProblems = fcListNew(c);
    fcListAdd(c, pp->noWarnProblems, x);
}
static const char* fcNoWarnMessage(FcCtx* c, const char* where, const char* code) {
    return fcFmt(c, "%s: '%s' is not the code of a warning - it switches nothing off (an error cannot be switched off)", where, code);
}
static void fcNoWarnDirective(FcPreprocessor* pp, FcSlice argument) {
    FcCtx* c = pp->ctx;
    int slot = fcPreSlot(pp), i = 0;
    FcList** codes = slot > 0 ? &((FcIncludedFile*)pp->mapFiles->items[slot - 1])->noWarn : &pp->noWarn;
    bool any = false;
    while (i < argument.n) {
        uint16_t ch = argument.p[i];
        int start = i;
        const char* code;
        if (ch == ',' || fcIsWhiteSpace(ch)) { i++; continue; }
        if (ch == '/' && i + 1 < argument.n && argument.p[i + 1] == '/') break;
        while (i < argument.n && argument.p[i] != ',' && !fcIsWhiteSpace(argument.p[i]) && !(argument.p[i] == '/' && i + 1 < argument.n && argument.p[i + 1] == '/')) i++;
        any = true;
        code = fcWarningCodeOf(c, fc8FromU16(c, argument.p + start, i - start));
        if (!fcIsWarningCode(code)) { fcNoWarnProblem(pp, fcNoWarnMessage(c, "'#nowarn'", code)); continue; }
        if (!*codes) *codes = fcListNew(c);
        if (!fcListHasStr(*codes, code)) fcListAdd(c, *codes, (void*)code);
    }
    if (!any) fcNoWarnProblem(pp, "'#nowarn' expects the codes of the warnings it switches off, e.g. '#nowarn TC022, E6004'");
}
static void fcHoldWarning(FcCtx* c, FcDiagnostic* d) {
    FcPreprocessor* pp = c->heldWarnings;
    FcHeldWarning* h = (FcHeldWarning*)fcAlloc(c, sizeof *h);
    h->slot = fcPreSlot(pp);
    h->d = d;
    if (!pp->held) pp->held = fcListNew(c);
    fcListAdd(c, pp->held, h);
}
/* every `#nowarn` of the source is read (or it cannot be read further): the warnings held back are collected, unless the file they came up in switches them off */
static void fcReleaseWarnings(FcPreprocessor* pp, struct FcPreprocessor* before) {
    FcCtx* c = pp->ctx;
    int i;
    c->heldWarnings = before;
    for (i = 0; pp->held && i < pp->held->count; i++) {
        const FcHeldWarning* h = (const FcHeldWarning*)pp->held->items[i];
        if (!fcNoWarnHas(h->slot > 0 ? ((const FcIncludedFile*)pp->mapFiles->items[h->slot - 1])->noWarn : pp->noWarn, h->d->code)) fcCollect(c, h->d);
    }
}

/* `^[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*$` */
static bool fcUsingName(FcSlice s) {
    int i = 0;
    for (;;) {
        if (i >= s.n || !fcIsNameStart(s.p[i])) return false;
        i++;
        while (i < s.n && fcIsNamePart(s.p[i])) i++;
        if (i == s.n) return true;
        if (s.p[i] != '.') return false;
        i++;
    }
}

/* ---- paths (Path.GetFullPath, Path.Combine, Path.GetDirectoryName) ---- */
static bool fcIsSep(char ch) {
#ifdef _WIN32
    return ch == '/' || ch == '\\';
#else
    return ch == '/';
#endif
}
static const char* fcFullPath(FcCtx* c, const char* basePath, const char* path) {
    FcBuf joined = {0};
    const char** parts;
    int count = 0, i;
    const char* p;
    FcBuf out = {0};
#ifdef _WIN32
    /* (Windows: a path with its drive is rooted; the result is C:/a/b) */
    char drive[3] = { 0, 0, 0 };
    bool rooted = fcIsSep(path[0]) || (path[0] && path[1] == ':');
    if (!rooted) {
        if (!(fcIsSep(basePath[0]) || (basePath[0] && basePath[1] == ':'))) {
            char cwd[4096];
            if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, ".");
            fcBufStr(&joined, cwd);
            fcBufChar(&joined, '/');
        }
        fcBufStr(&joined, basePath);
        fcBufChar(&joined, '/');
    }
    fcBufStr(&joined, path);
    if (joined.p[0] && joined.p[1] == ':') { drive[0] = joined.p[0]; drive[1] = ':'; joined.p[0] = '/'; joined.p[1] = '/'; }
    else if (fcIsSep(joined.p[0])) {
        char cwd[8];
        if (getcwd(cwd, sizeof cwd) && cwd[1] == ':') { drive[0] = cwd[0]; drive[1] = ':'; }   /* (\x: the drive of the working folder) */
    }
#else
    if (!fcIsSep(path[0])) {
        if (!fcIsSep(basePath[0])) {
            char cwd[4096];
#ifdef _WIN32
            if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, ".");
#else
            if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, ".");
#endif
            fcBufStr(&joined, cwd);
            fcBufChar(&joined, '/');
        }
        fcBufStr(&joined, basePath);
        fcBufChar(&joined, '/');
    }
    fcBufStr(&joined, path);
#endif
    parts = (const char**)fcAlloc(c, sizeof(char*) * (joined.len + 1));
    for (p = joined.p; *p;) {
        const char* s;
        while (*p && fcIsSep(*p)) p++;
        s = p;
        while (*p && !fcIsSep(*p)) p++;
        if (p == s) break;
        if (p - s == 1 && s[0] == '.') continue;
        if (p - s == 2 && s[0] == '.' && s[1] == '.') { if (count > 0) count--; continue; }
        parts[count++] = fcStrN(c, s, (size_t)(p - s));
    }
    fcBufStr(&out, "");
#ifdef _WIN32
    fcBufStr(&out, drive);
#endif
    for (i = 0; i < count; i++) { fcBufChar(&out, '/'); fcBufStr(&out, parts[i]); }
    if (count == 0) fcBufChar(&out, '/');
    fcBufFree(&joined);
    return fcBufDone(c, &out);
}
/* the root of a file system: "/" (Windows: "C:/", "C:" as well) */
static bool fcIsRootDir(const char* p) {
#ifdef _WIN32
    if (p[0] && p[1] == ':' && (!p[2] || (fcIsSep(p[2]) && !p[3]))) return true;
#endif
    return fcIsSep(p[0]) && !p[1];
}
static const char* fcDirectoryName(FcCtx* c, const char* fullPath) {
    const char* last = NULL;
    const char* p;
    for (p = fullPath; *p; p++) if (fcIsSep(*p)) last = p;
#ifdef _WIN32
    /* (the drive: C:/a -> C:/, C:/ stays) */
    if (fullPath[0] && fullPath[1] == ':' && (!last || last == fullPath + 2)) return fcFmt(c, "%.2s/", fullPath);
#endif
    if (!last) return ".";
    if (last == fullPath) return "/";
    return fcStrN(c, fullPath, (size_t)(last - fullPath));
}
static bool fcFileExists(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

static void fcProcessInner(FcPreprocessor* pp, const uint16_t* source, int length, const char* basePath, FcU16* out);
/* the markup generators (MarkupFiles in biscuitgenerator.c, after the frontend in forge.c) */
static bool fmIsGenerated(const char* path);
static bool fmIsBuiltinGenerated(const char* path);
_Noreturn static void gxThrowInputError(FcCtx* c, const char* fullPath);   /* (tools/generate.c) */
static const char* fmGenerateScript(FcCtx* c, const char* path, const uint16_t* text, int n);
static const char* fmGenerateScriptFrom(FcCtx* c, const char* path, const uint16_t* text, int n, const uint16_t* includer, int includerLen);   /* (biscuitgenerator.c) */
static const char* fmBaseNameOf(const char* path) {
    const char* last = path;
    const char* p;
    for (p = path; *p; p++) if (*p == '/' || *p == '\\') last = p + 1;
    return last;
}

/* fcProcessFileRecursive; `line`: the line of the `#include` */
static void fcProcessFileRecursive(FcPreprocessor* pp, const char* fullPath, FcU16* out, int line) {
    FcCtx* c = pp->ctx;
    FcU16 text = {0};
    const uint16_t* copy;
    int n, slot = pp->slot;
    bool generated = false;
    if (fcListHasIStr(pp->includeChain, fullPath)) {
        FcBuf chain = {0};
        int i;
        fcBufStr(&chain, "");
        for (i = 0; i < pp->includeChain->count; i++) { if (i) fcBufStr(&chain, " -> "); fcBufStr(&chain, (const char*)pp->includeChain->items[i]); }
        fcPreError(c, fcFmt(c, "Circular include of '%s' (chain: %s -> %s).", fullPath, fcBufDone(c, &chain), fullPath));
    }
    if (!fcReadText(fullPath, &text)) fcPreError(c, fcFmt(c, "'%s' could not be read: %s", fullPath, "the file cannot be opened"));
    n = text.len;
    copy = (const uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(n + 1));
    if (n) memcpy((void*)copy, text.p, sizeof(uint16_t) * (size_t)n);
    fcU16Free(&text);
    /* a markup file of a user interface (docs/ui/markup.md) or a schematic (`.biscuit`, docs/circuits/README.md) is included as the script generated from it */
    if (fmIsGenerated(fullPath)) {
        const char* volatile script = NULL;
        FcU16 generatedText = {0};
        c->markupClass = NULL;
        FC_TRY(c) {
            script = fmGenerateScriptFrom(c, fullPath, copy, n, pp->hereText, pp->hereLen);
            if (c->markupClass) {
                if (!pp->markups) pp->markups = fcListNew(c);
                fcListAdd(c, pp->markups, (void*)c->markupClass);
                fcListAdd(c, pp->markups, (void*)fullPath);
            }
        } FC_CATCH(c) {
            if (c->err.kind != FC_ERR_MARKUP) fcRethrow(c);
            if (!fmIsBuiltinGenerated(fullPath)) gxThrowInputError(c, fullPath);   /* (a generator of a package: the error is the input's - its file and line) */
            fcPreError(c, fcFmt(c, "'%s': %s", fmBaseNameOf(fullPath), c->err.message));
        } FC_END_TRY;
        n = fcU16FromFc8(script, &generatedText);
        copy = (const uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(n + 1));
        if (n) memcpy((void*)copy, generatedText.p, sizeof(uint16_t) * (size_t)n);
        fcU16Free(&generatedText);
        generated = true;
    }
    pp->mapped = true;
    if (generated) {   /* (its lines are the `#include` line) */
        if (pp->genDepth++ == 0) { pp->genSlot = slot; pp->genLine = line; }
    } else {
        FcIncludedFile* f = (FcIncludedFile*)fcAlloc(c, sizeof *f);
        f->path = fullPath; f->includer = -1;
        fcListAdd(c, pp->mapFiles, f);
        pp->slot = pp->mapFiles->count;
    }
    fcListAdd(c, pp->includeChain, (void*)fullPath);
    FC_TRY(c) {
        fcProcessInner(pp, copy, n, fcDirectoryName(c, fullPath), out);
    } FC_CATCH(c) {
        /* (an error of the preprocessor in the included file: its file - the innermost; a generator's input error names its own) */
        if (c->err.kind == FC_ERR_PRE && !c->err.file && !generated) c->err.file = fullPath;
        fcRethrow(c);
    } FC_END_TRY;
    pp->includeChain->count--;
    if (generated) pp->genDepth--;
    pp->slot = slot;
}

static const char* fcValueKindName(FcTokenType t) {
    switch (t) {
        case TT_StringLiteral: return "String";
        case TT_IntLiteral: return "Int";
        case TT_FloatLiteral: return "Float";
        case TT_CharLiteral: return "Char";
        case TT_True: case TT_False: return "Bool";
        default: return "Undefined";
    }
}

static void fcLexDirectiveArgs(FcCtx* c, FcSlice argText, const char* defName, int line, FcTokens* out) {
    FC_TRY(c) {
        *out = fcTokenize(c, argText.p, argText.n);
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_LEX) fcRethrow(c);
        fcPreError(c, fcFmt(c, "Invalid parameters for '#%s' (line %d): %s (%d:%d)", defName, line, c->err.message, c->err.line, c->err.column));
    } FC_END_TRY;
}

/* ParseDirectiveArgs + ReadDirectiveLiteral: the tokens of the values (the kind of a value is all a handler here asks) */
static FcList* fcParseDirectiveArgs(FcCtx* c, FcSlice argText, const char* defName, int paramCount, int line) {
    FcTokens tokens;
    FcList* values = fcListNew(c);
    int i = 0;
    if (paramCount == 0) {
        if (fcSliceTrim(argText).n > 0) fcPreError(c, fcFmt(c, "'#%s' expects no parameters (line %d).", defName, line));
        return values;
    }
    fcLexDirectiveArgs(c, argText, defName, line, &tokens);
    while (i < tokens.count && tokens.items[i].type != TT_Eof) {
        FcToken* tok = &tokens.items[i];
        switch (tok->type) {
            case TT_StringLiteral: case TT_IntLiteral: case TT_FloatLiteral: case TT_CharLiteral: case TT_True: case TT_False: case TT_Undefined:
                fcListAdd(c, values, tok);
                i++;
                break;
            case TT_Minus:
                i++;
                if (i >= tokens.count || (tokens.items[i].type != TT_IntLiteral && tokens.items[i].type != TT_FloatLiteral))
                    fcPreError(c, fcFmt(c, "Expected a number after '-' in the parameters of '#%s' (line %d).", defName, line));
                fcListAdd(c, values, &tokens.items[i]);
                i++;
                break;
            default:
                fcPreError(c, fcFmt(c, "Expected a literal value (string/number/char/bool/undefined) in the parameters of '#%s', not '%s' (line %d).",
                    defName, tok->lexeme, line));
        }
        if (i < tokens.count && tokens.items[i].type == TT_Comma) { i++; continue; }
        break;
    }
    if (i < tokens.count && tokens.items[i].type != TT_Eof)
        fcPreError(c, fcFmt(c, "Unexpected token '%s' in the parameters of '#%s' (line %d).", tokens.items[i].lexeme, defName, line));
    if (values->count != paramCount)
        fcPreError(c, fcFmt(c, "'#%s' expects %d parameters, got %d (line %d).", defName, paramCount, values->count, line));
    return values;
}

/* the handler of `#include` */
static void fcIncludeHandler(FcPreprocessor* pp, const char* basePath, FcList* args, int line, FcU16* out) {
    FcCtx* c = pp->ctx;
    FcToken* arg = (FcToken*)args->items[0];
    const char* relativePath;
    const char* fullPath;
    if (arg->type != TT_StringLiteral)
        fcPreError(c, fcFmt(c, "'#include' expects a string as the path, not %s (line %d).", fcValueKindName(arg->type), line));
    relativePath = arg->stringValue;
    fullPath = fcFullPath(c, basePath, relativePath);
    if (fcListHasIStr(pp->alreadyIncluded, fullPath)) return;   /* already inserted (anywhere in the whole composition) */
    fcListAdd(c, pp->alreadyIncluded, (void*)fullPath);
    fcSeen(c, fullPath);
    if (!fcFileExists(fullPath))
        fcPreError(c, fcFmt(c, "'#include \"%s\"' - file not found: '%s' (line %d).", relativePath, fullPath, line));
    fcProcessFileRecursive(pp, fullPath, out, line);
}

/* Where line `line` of source `source` (a line of its text after the preprocessor, as the lexer and the parser count) comes from: returns its line there.
 * *src (unless NULL): the source the line tables name for it - the source itself, or an included file as a source after the program's
 * (FcCtx.lineSourceCount + its index in lineIncluded); *file (unless NULL): NULL for the source's own file, else the full path of the included file. */
static int fcLineOrigin(const FcCtx* c, int source, int line, int* src, const char** file) {
    const FcLineMap* m;
    int at, slot, r;
    if (src) *src = source;
    if (file) *file = NULL;
    if (!c->lineSources || source < 0 || source >= c->lineSourceTotal || line <= 0 || !c->lineSources[source]) return line;
    m = c->lineSources[source]->lines;
    if (!m || m->count == 0) return line;
    at = line <= m->count ? line - 1 : m->count - 1;
    slot = m->slot[at];
    r = m->line[at] + (line > m->count ? line - m->count : 0);
    if (slot > 0) {
        if (src) *src = c->lineSourceCount + m->firstIncluded + slot - 1;
        if (file) *file = ((const FcIncludedFile*)m->files->items[slot - 1])->path;
    }
    return r;
}

/* the warning `code` at line `line` of source `source` (as fcLineOrigin takes them) is switched off: by `#nowarn` in the file the line is of, or by the
 * project the source belongs to */
static bool fcMutedAt(const FcCtx* c, int source, int line, const char* code) {
    const FcProcessed* p;
    const FcLineMap* m;
    int slot = 0;
    if (!c->lineSources || source < 0 || source >= c->lineSourceTotal || !c->lineSources[source]) return false;
    p = c->lineSources[source];
    if (fcNoWarnHas(p->projectNoWarn, code)) return true;
    m = p->lines;
    if (m && m->count > 0 && line > 0) slot = m->slot[line <= m->count ? line - 1 : m->count - 1];
    return fcNoWarnHas(slot > 0 ? ((const FcIncludedFile*)m->files->items[slot - 1])->noWarn : p->noWarn, code);
}
/* what the `#nowarn` lines of the program's own files name wrongly: E2025 (a package or a library says it when it is built itself) */
static void fcNoWarnReport(FcCtx* c) {
    int i, k;
    if (!c->collecting) return;
    for (i = 0; i < c->lineSourceTotal; i++) {
        const FcProcessed* p = c->lineSources[i];
        if (!p || p->module || !p->noWarnProblems) continue;
        for (k = 0; k < p->noWarnProblems->count; k++) {
            const FcNoWarnProblem* x = (const FcNoWarnProblem*)p->noWarnProblems->items[k];
            fcCollect(c, fcDiagAt(c, i, x->line, x->message, FC_SEV_WARNING, "E2025", p->name, 0));
        }
    }
}

/* pjIsCode: the index is not in a string or behind `//` */
static bool fcIsCodeAt(const uint16_t* line, int n, int index) {
    bool inString = false;
    int i;
    for (i = 0; i < index; i++) {
        uint16_t ch = line[i];
        if (inString) { if (ch == '\\') i++; else if (ch == '"') inString = false; }
        else if (ch == '"') inString = true;
        else if (ch == '/' && i + 1 < n && line[i + 1] == '/') return false;
    }
    return !inString;
}
static bool fcIsWordUnit(uint16_t ch) { return fcIsLetterOrDigit(ch) || ch == '_'; }
static bool fcIsRegexSpace(uint16_t ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v' || fcIsWhiteSpace(ch); }
/* the first number of the resources of a plugin (fire_rt.h fireResourceBase: the runtime finds the plugin's files by it) */
int fcPluginResourceBase(const char* name) {
    uint32_t h = 2166136261u;
    while (*name) { h ^= (uint8_t)*name++; h *= 16777619u; }
    return (int)((h % 32766u + 1u) << 16);
}
/* fcResolveResources: `new Resource("path")` in the code of a line becomes `new Resource(<id>)` (the regex
 * \bnew\s+Resource\s*\(\s*"((?:[^"\\]|\\.)*)"\s*\)) */
static void fcResolveResources(FcCtx* c, FcSlice line, const char* basePath, int lineNo, FcU16* out) {
    static const uint16_t kResource[] = { 'R', 'e', 's', 'o', 'u', 'r', 'c', 'e' };
    const uint16_t* p = line.p;
    int n = line.n, i = 0, copied = 0;
    while (i + 3 <= n) {
        int j, strStart, strEnd;
        if (!(p[i] == 'n' && p[i + 1] == 'e' && p[i + 2] == 'w' && (i == 0 || !fcIsWordUnit(p[i - 1])) && (i + 3 >= n || !fcIsWordUnit(p[i + 3])))) { i++; continue; }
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
            /* Regex.Unescape of the path */
            FcU16 path = {0};
            const char* rel;
            const char* full;
            int k, id = -1;
            char num[32];
            for (k = strStart; k < strEnd; k++) {
                uint16_t ch = p[k];
                if (ch == '\\' && k + 1 < strEnd) {
                    uint16_t e = p[++k];
                    fcU16Unit(&path, e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e);
                } else fcU16Unit(&path, ch);
            }
            rel = fc8FromU16(c, path.p, path.len);
            fcU16Free(&path);
            full = fcFullPath(c, basePath, rel);
            fcSeen(c, full);
            if (!fcFileExists(full)) fcPreError(c, fcFmt(c, "Resource file not found: '%s' ('%s', line %d).", rel, full, lineNo));
            for (k = 0; k < c->resourcePaths->count; k++) if (strcmp((const char*)c->resourcePaths->items[k], full) == 0) id = k;
            if (id < 0) {
                if (!c->resourcesNamedOnly) fcResourceAdded(c, full, rel);   /* (a model becomes fire's model file now: model/command.c) */
                id = c->resourcePaths->count; fcListAdd(c, c->resourcePaths, (void*)full); if (c->resourceNames) fcListAdd(c, c->resourceNames, (void*)rel);
            }
            fcU16Put(out, p + copied, i - copied);
            snprintf(num, sizeof num, "new Resource(%d)", c->resourceBase + id);
            for (k = 0; num[k]; k++) fcU16Unit(out, (uint16_t)num[k]);
            copied = j;
        }
        i = j;
    }
    fcU16Put(out, p + copied, n - copied);
}

static bool fcU16EndsWithNewline(const FcU16* b, int from) { return b->len > from && b->p[b->len - 1] == '\n'; }

static void fcProcessInner(FcPreprocessor* pp, const uint16_t* source, int length, const char* basePath, FcU16* out) {
    FcCtx* c = pp->ctx;
    FcCondState conditional = {0};
    FcInlineCScan inlineC = {0};
    int lineStart = 0, lineNo = 0;
    const uint16_t* hereBefore = pp->hereText;
    int hereLenBefore = pp->hereLen;
    pp->hereText = source;
    pp->hereLen = length;
    for (;;) {
        int end = lineStart;
        FcSlice line;
        const char* name;
        FcSlice argument;
        bool hasArgument, match;
        while (end < length && source[end] != '\n') end++;
        line.p = source + lineStart;
        line.n = end - lineStart;
        while (line.n > 0 && line.p[line.n - 1] == '\r') line.n--;
        if (fcInlineInBody(&inlineC)) {
            fcInlineFeed(&inlineC, line);
            fcU16Put(out, line.p, line.n);
            fcPreLine(pp, out, lineNo + 1);
            goto next;
        }
        match = fcDirectiveLine(c, line, &name, &argument, &hasArgument);
        if (!match && fcCondActive(&conditional)) fcInlineFeed(&inlineC, line);
        if (!match) {
            if (fcCondActive(&conditional)) {
                if (c->resourcePaths) fcResolveResources(c, line, basePath, lineNo + 1, out);
                else fcU16Put(out, line.p, line.n);
            }
            fcPreLine(pp, out, lineNo + 1);
            goto next;
        }
        if (fcCondTryHandle(c, &conditional, name, argument, lineNo + 1, c->symbols)) { fcPreLine(pp, out, lineNo + 1); goto next; }
        if (!fcCondActive(&conditional)) { fcPreLine(pp, out, lineNo + 1); goto next; }
        if (fcAsciiIEq(name, "using")) {
            FcSlice usingArg = fcSliceTrim(argument);
            if (!fcUsingName(usingArg))
                fcPreError(c, fcFmt(c, "'#using' expects a (possibly dotted) namespace name, not '%s' (line %d).", fcSliceText(c, usingArg), lineNo + 1));
            fcListAdd(c, pp->usings, (void*)fcSliceText(c, usingArg));
            fcPreLine(pp, out, lineNo + 1);
            goto next;
        }
        if (fcAsciiIEq(name, "nowarn")) { fcNoWarnDirective(pp, argument); fcPreLine(pp, out, lineNo + 1); goto next; }
        {
            size_t k;
            const FcDirectiveDef* def = NULL;
            for (k = 0; k < sizeof fcDirectives / sizeof fcDirectives[0]; k++) if (fcAsciiIEq(name, fcDirectives[k].name)) def = &fcDirectives[k];
            if (!def) { fcU16Put(out, line.p, line.n); fcPreLine(pp, out, lineNo + 1); goto next; }
            {
                FcList* args = fcParseDirectiveArgs(c, argument, def->name, def->paramCount, lineNo + 1);
                int before = out->len;
                if (strcmp(def->name, "include") == 0) fcIncludeHandler(pp, basePath, args, lineNo + 1, out);
                else if (c->directiveHook) { c->directiveLine = pp->mapCount + 1; c->directiveHook(c, c->directiveState, def->name, args, lineNo + 1, pp->importNamespaces); }
                if (out->len > before) { if (!fcU16EndsWithNewline(out, before)) fcPreLine(pp, out, lineNo + 1); }
                else fcPreLine(pp, out, lineNo + 1);
            }
        }
    next:
        lineNo++;
        if (end >= length) break;
        lineStart = end + 1;
    }
    fcCondEnsureClosed(c, &conditional);
    free(conditional.frames);
    pp->hereText = hereBefore;
    pp->hereLen = hereLenBefore;
}

/* fcProcessInner, and on an error the buffer freed (an error of a directive's handler) */
static void fcProcessGuarded(FcPreprocessor* pp, const uint16_t* source, int length, const char* basePath, FcU16* out) {
    FcCtx* c = pp->ctx;
    FC_TRY(c) {
        fcProcessInner(pp, source, length, basePath, out);
    } FC_CATCH(c) {
        fcU16Free(out);
        fcRethrow(c);
    } FC_END_TRY;
}

/* Preprocesses a source: `basePath` is the folder its includes are found from, the symbols of `#if` are those of the context */
FcProcessed* fcPreprocess(FcCtx* c, const uint16_t* source, int length, const char* basePath) {
    FcPreprocessor pp;
    FcU16 out = {0};
    FcProcessed* r = (FcProcessed*)fcAlloc(c, sizeof *r);
    uint16_t* copy;
    struct FcPreprocessor* heldBefore;
    int i;
    pp.ctx = c;
    pp.includeChain = fcListNew(c);
    pp.usings = fcListNew(c);
    pp.importNamespaces = fcListNew(c);
    pp.alreadyIncluded = c->sharedIncluded ? c->sharedIncluded : fcListNew(c);
    pp.mapSlot = pp.mapLine = NULL; pp.mapCount = pp.mapCap = 0;
    pp.mapFiles = fcListNew(c);
    pp.markups = NULL;
    pp.slot = 0; pp.genDepth = 0; pp.genSlot = pp.genLine = 0;
    pp.mapped = false;
    pp.hereText = NULL; pp.hereLen = 0;
    pp.noWarn = pp.noWarnProblems = pp.held = NULL;
    heldBefore = c->heldWarnings;
    c->heldWarnings = &pp;
    fcU16Put(&out, NULL, 0);
    FC_TRY(c) {
        fcProcessGuarded(&pp, source, length, basePath, &out);
    } FC_CATCH(c) {
        free(pp.mapSlot); free(pp.mapLine);
        fcReleaseWarnings(&pp, heldBefore);
        fcRethrow(c);
    } FC_END_TRY;
    fcReleaseWarnings(&pp, heldBefore);
    r->noWarn = pp.noWarn;
    r->projectNoWarn = c->noWarnNow;
    r->markups = pp.markups;
    r->noWarnProblems = pp.noWarnProblems;
    r->lines = NULL;
    if (pp.mapped) {
        FcLineMap* m = (FcLineMap*)fcAlloc(c, sizeof *m);
        m->count = pp.mapCount;
        m->slot = (int*)fcAlloc(c, sizeof(int) * (size_t)(pp.mapCount + 1));
        m->line = (int*)fcAlloc(c, sizeof(int) * (size_t)(pp.mapCount + 1));
        if (pp.mapCount) { memcpy(m->slot, pp.mapSlot, sizeof(int) * (size_t)pp.mapCount); memcpy(m->line, pp.mapLine, sizeof(int) * (size_t)pp.mapCount); }
        m->files = pp.mapFiles;
        m->firstIncluded = 0;
        r->lines = m;
    }
    free(pp.mapSlot); free(pp.mapLine);
    copy = (uint16_t*)fcAlloc(c, sizeof(uint16_t) * (size_t)(out.len + 1));
    if (out.len) memcpy(copy, out.p, sizeof(uint16_t) * (size_t)out.len);
    r->source = copy;
    r->length = out.len;
    fcU16Free(&out);
    r->usings = pp.usings;
    for (i = 0; i < pp.importNamespaces->count; i++)
        if (!fcListHasStr(r->usings, (const char*)pp.importNamespaces->items[i])) fcListAdd(c, r->usings, pp.importNamespaces->items[i]);
    r->importNamespaces = pp.importNamespaces;
    return r;
}
