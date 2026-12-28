/* native/forge/build/pch.c - the precompiled header of the runtime for the units of a split build (docs/spec/NATIVE_BACKEND.md "Precompiled headers").
 *
 * Every unit of a split program (and of a library module in units) begins with `#include "fire_program.h"`, whose first lines - the configuration of the
 * runtime (#define FIRE_TARGET ..., FIRE_EXCEPTIONS, FIRE_NDIMS, ...) and `#include "fire_rt.h"` - are the same in every unit: the compiler parses the
 * runtime (16 000 lines and the platform layer) once per unit. Those lines are the prefix of the header; forge compiles it once to a precompiled header
 * and the units include it first (gcc: `-include <dir>/fire_pch.h` next to fire_pch.h.gch; clang: `-include-pch <dir>/fire_pch.pch`; msvc: /Yc to make it,
 * /Yu /FI /Fp to use it, both with /Yl-: no unit refers to a symbol of the object of /Yc, which no program links - else LNK2011). The header then includes the prefix once more: its macros are the same, the runtime's include guard skips the rest.
 *
 * Kept in the user-wide native cache next to the objects and programs: <cache>/<target>/pch/<key>/ - the key is the SHA-256 over the compiler (kind, program:
 * path, size, time), the command of the units (the flags: defines, -O, -fwrapv, ...; the folders neutral), the prefix (the mode, the int and float width,
 * the stack guard, the features of the program) and the text of every header it includes from the build folder (fire_rt.h, cc/, platform/: copied into the
 * key's folder, which the PCH is built from - stable paths). A different compiler, flag or header is another key: a stale PCH is never used, the old ones
 * go (the newest NB_PCH_KEPT stay).
 * Only units that begin with the include of the header (and macros that no header of the prefix names - FIRE_NATIVES_UNIT) take it; unit 0 defines
 * FIRE_RT_IMPLEMENTATION first and compiles as before. Built only when at least two such units are compiled (not taken from the object cache); used when
 * it exists. Never for Open Watcom, TinyCC, Emscripten, a custom toolchain or a debug build with msvc (a debug build with gcc or clang takes it: its debug
 * information names the copies of the headers in the cache, which stay).
 * It never breaks a build: off (FIRE_PCH=0, `"pch": false` in fire.native.json), a failed build of it (failed.txt in its folder: not tried again), a unit
 * that does not compile with it (compiled again without it; broken.txt: not used again) - the units include the runtime as text, the log says so once.
 * The objects do not depend on it (the object cache's key is made without it), nor does the key of the program cache.
 * `forge prepare-headers` builds them ahead (nbPrepareHeadersMain): small programs of the common shapes, for the toolchain of the machine, normal and quick. */

#define NB_PCH_KEPT 16

/* FIRE_PCH (0 off, else on) before `"pch"` of fire.native.json; on by default. *why: what turned it off */
static bool nbPchOn(const NbConfig* config, const char** why) {
    const char* e = getenv("FIRE_PCH");
    if (e && *e) {
        if (streq0(e, "0")) { *why = "FIRE_PCH=0"; return false; }
        return true;
    }
    if (config && config->pch == 0) { *why = "\"pch\": false in fire.native.json"; return false; }
    return true;
}
/* the kinds of toolchain that have precompiled headers (the others: silently without) */
static bool nbPchKind(const char* kind) { return streq0(kind, "gcc") || streq0(kind, "clang") || streq0(kind, "msvc"); }
static const char* nbPchFileName(const char* kind) { return streq0(kind, "gcc") ? "fire_pch.h.gch" : "fire_pch.pch"; }

/* a line of text: [p, e) without the spaces in front; the directive of a preprocessor line ("define", "include", ...) and what follows it */
static const char* nbPchSkipSpace(const char* p, const char* e) { while (p < e && (*p == ' ' || *p == '\t')) p++; return p; }
static bool nbPchDirective(const char* p, const char* e, const char* word, const char** rest) {
    size_t n = strlen(word);
    if (p >= e || *p != '#') return false;
    p = nbPchSkipSpace(p + 1, e);
    if ((size_t)(e - p) < n || memcmp(p, word, n) != 0) return false;
    p += n;
    if (p < e && (isalnum((unsigned char)*p) || *p == '_')) return false;
    *rest = nbPchSkipSpace(p, e);
    return true;
}
static const char* nbPchIdent(FcCtx* c, const char* p, const char* e) {
    const char* s = p;
    while (p < e && (isalnum((unsigned char)*p) || *p == '_')) p++;
    return p > s ? fcStrN(c, s, (size_t)(p - s)) : NULL;
}
/* a comment line ("// ...", or "/ * ... * /" alone on the line) or an empty one */
static bool nbPchBlank(const char* p, const char* e) {
    while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
    if (p == e) return true;
    if (e - p >= 2 && p[0] == '/' && p[1] == '/') return true;
    return e - p >= 4 && p[0] == '/' && p[1] == '*' && e[-2] == '*' && e[-1] == '/';
}

/* The header a unit includes first (its folder + the name) and the macros it defines before that (defines); NULL: it does not begin so. */
static const char* nbPchUnitHeader(FcCtx* c, const char* source, FcList* defines) {
    size_t n = 0;
    uint8_t* data = fbReadFile(source, &n);
    const char* p;
    const char* end;
    const char* r = NULL;
    if (!data) return NULL;
    p = (const char*)data;
    end = p + n;
    while (p < end) {
        const char* e = memchr(p, '\n', (size_t)(end - p));
        const char* t;
        const char* rest;
        if (!e) e = end;
        t = nbPchSkipSpace(p, e);
        if (nbPchBlank(t, e)) { p = e + 1; continue; }
        if (nbPchDirective(t, e, "define", &rest)) {
            const char* name = nbPchIdent(c, rest, e);
            if (!name) break;
            fcListAdd(c, defines, (void*)name);
            p = e + 1;
            continue;
        }
        if (nbPchDirective(t, e, "include", &rest) && rest < e && *rest == '"') {
            const char* q = memchr(rest + 1, '"', (size_t)(e - rest - 1));
            if (q) r = nbCombine(c, nbDirName(c, source), fcStrN(c, rest + 1, (size_t)(q - rest - 1)));
        }
        break;
    }
    free(data);
    return r;
}

/* The prefix of a header: its #define and #include lines from the top up to the last #include (without its include guard and the comments); NULL: none. */
static const char* nbPchPrefix(FcCtx* c, const char* text, size_t n) {
    const char* p = text;
    const char* end = text + n;
    const char* guard = NULL;
    bool first = true;
    FcBuf out = {0};
    size_t lastInclude = 0;
    fcBufStr(&out, "");
    while (p < end) {
        const char* e = memchr(p, '\n', (size_t)(end - p));
        const char* t;
        const char* rest;
        const char* le;
        if (!e) e = end;
        le = e;
        while (le > p && (le[-1] == '\r' || le[-1] == ' ' || le[-1] == '\t')) le--;
        t = nbPchSkipSpace(p, e);
        p = e + 1;
        if (nbPchBlank(t, e)) continue;
        if (first && nbPchDirective(t, e, "ifndef", &rest)) { guard = nbPchIdent(c, rest, e); first = false; if (!guard) break; continue; }
        first = false;
        if (guard) {
            /* (the include guard: #ifndef X then #define X) */
            const char* name = nbPchDirective(t, e, "define", &rest) ? nbPchIdent(c, rest, e) : NULL;
            if (!name || !streq0(name, guard)) { lastInclude = 0; break; }
            guard = NULL;
            continue;
        }
        if (nbPchDirective(t, e, "define", &rest)) { fcBufPut(&out, t, (size_t)(le - t)); fcBufChar(&out, '\n'); continue; }
        if (nbPchDirective(t, e, "include", &rest)) { fcBufPut(&out, t, (size_t)(le - t)); fcBufChar(&out, '\n'); lastInclude = out.len; continue; }
        break;
    }
    if (lastInclude == 0) { fcBufFree(&out); return NULL; }
    out.len = lastInclude;
    out.p[lastInclude] = 0;
    return fcBufDone(c, &out);
}

/* a path with its "." and ".." folders resolved (the separators '/') */
static const char* nbPchNormal(FcCtx* c, const char* path) {
    FcList* parts = fgSplit(c, fgReplace(c, path, "\\", "/"), '/');
    FcList* out = fcListNew(c);
    FcBuf b = {0};
    int i;
    for (i = 0; i < parts->count; i++) {
        const char* s = (const char*)parts->items[i];
        if (streq0(s, ".") || (!*s && i > 0)) continue;
        if (streq0(s, "..") && out->count > 1) { out->count--; continue; }
        fcListAdd(c, out, (void*)s);
    }
    fcBufStr(&b, "");
    for (i = 0; i < out->count; i++) { if (i > 0) fcBufChar(&b, '/'); fcBufStr(&b, (const char*)out->items[i]); }
    return fcBufDone(c, &b);
}

/* What the prefix includes from the build folder, file by file (rel: below the folder; text: its content), in the order they are reached. */
typedef struct NbPchFile { const char* rel; const char* text; size_t len; } NbPchFile;
typedef struct NbPchScan { FcCtx* c; const char* root; FcDict* seen; FcDict* macros; FcList* files; bool outside; } NbPchScan;
static void nbPchScan(NbPchScan* s, const char* fromDir, const char* text, size_t n);
/* one file an include names: below the folder of the one that includes it or below the build folder; copied with what it includes */
static void nbPchScanFile(NbPchScan* s, const char* fromDir, const char* name) {
    FcCtx* c = s->c;
    const char* candidates[2];
    int k;
    candidates[0] = nbPchNormal(c, nbCombine(c, fromDir, name));
    candidates[1] = nbPchNormal(c, nbCombine(c, s->root, name));
    for (k = 0; k < 2; k++) {
        const char* path = candidates[k];
        size_t rl = strlen(s->root);
        uint8_t* data;
        size_t len = 0;
        NbPchFile* f;
        if (!nbFileExists(path)) continue;
        if (strncmp(path, s->root, rl) != 0 || path[rl] != '/') { s->outside = true; return; }
        if (!fcSetAdd(s->seen, path)) return;
        if (!(data = fbReadFile(path, &len))) return;
        f = (NbPchFile*)fcAlloc(c, sizeof *f);
        f->rel = fcStr(c, path + rl + 1);
        f->text = fcStrN(c, (const char*)data, len);
        f->len = len;
        free(data);
        fcListAdd(c, s->files, f);
        nbPchScan(s, nbDirName(c, path), f->text, f->len);
        return;
    }
}
static void nbPchScan(NbPchScan* s, const char* fromDir, const char* text, size_t n) {
    FcCtx* c = s->c;
    const char* p = text;
    const char* end = text + n;
    while (p < end) {
        const char* e = memchr(p, '\n', (size_t)(end - p));
        const char* t;
        const char* rest;
        if (!e) e = end;
        t = nbPchSkipSpace(p, e);
        p = e + 1;
        if (nbPchDirective(t, e, "define", &rest)) {
            /* (`#define FIRE_PLATFORM_HEADER "platform/posix/fire_platform.h"`: an include through a macro) */
            const char* id = nbPchIdent(c, rest, e);
            const char* v = id ? nbPchSkipSpace(rest + strlen(id), e) : NULL;
            const char* q = v && v < e && *v == '"' ? memchr(v + 1, '"', (size_t)(e - v - 1)) : NULL;
            if (q) {
                /* (every value: the #if around is not evaluated - `platform/windows/...` and `platform/posix/...` are both copied) */
                FcList* values = (FcList*)fcDictGet(s->macros, id);
                if (!values) { values = fcListNew(c); fcDictPut(s->macros, id, values); }
                fcListAdd(c, values, (void*)fcStrN(c, v + 1, (size_t)(q - v - 1)));
            }
            continue;
        }
        if (!nbPchDirective(t, e, "include", &rest) || rest >= e) continue;
        {
            FcList* names = fcListNew(c);
            int m;
            if (*rest == '"') {
                const char* q = memchr(rest + 1, '"', (size_t)(e - rest - 1));
                if (q) fcListAdd(c, names, (void*)fcStrN(c, rest + 1, (size_t)(q - rest - 1)));
            } else if (*rest != '<') {
                const char* id = nbPchIdent(c, rest, e);
                FcList* values = id ? (FcList*)fcDictGet(s->macros, id) : NULL;
                if (values) names = values;
            }
            /* (none: a system header - the compiler's stamp stands for it) */
            for (m = 0; m < names->count; m++) nbPchScanFile(s, fromDir, (const char*)names->items[m]);
        }
    }
}

/* the arguments of a unit with its own files neutral (the files of one PCH: the units with the same) */
static const char* nbPchSignature(FcCtx* c, const NbCommand* k, const char* root, const char* workDir) {
    const char* a = fgReplace(c, k->args, fcFmt(c, "\"%s\"", k->source), "\"<src>\"");
    a = fgReplace(c, a, fcFmt(c, "\"%s\"", k->output), "\"<obj>\"");
    return fgReplace(c, fgReplace(c, a, root, "<build>"), workDir, "<build>");
}

/* A group of units with the same header and the same command: one PCH. */
typedef struct NbPchGroup { const char* header; const char* signature; NbCommand* first; FcList* units; FcList* defines; } NbPchGroup;

/* Writes a file into the folder of the key unless it is there (the paths a PCH was built from stay as they were - clang checks them). */
static bool nbPchPut(FcCtx* c, const char* path, const char* text, size_t n) {
    const char* temp;
    if (nbFileExists(path)) return true;
    temp = fcFmt(c, "%s.%s.tmp", path, nbGuid(c));
    if (!nbWriteBytes(c, temp, text, n)) return false;
    if (rename(temp, path) != 0) { remove(temp); return nbFileExists(path); }
    return true;
}
/* Leaves the newest NB_PCH_KEPT folders of the PCHs of a target. */
static void nbPchTrim(FcCtx* c, const char* folder) {
    FcList* aged = fcListNew(c);
    DIR* d = opendir(folder);
    struct dirent* e;
    int i;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        const char* full;
        struct stat st;
        if (e->d_name[0] == '.') continue;
        full = nbCombine(c, folder, e->d_name);
        if (nbDirExists(full) && stat(full, &st) == 0) { NbAged* a = (NbAged*)fcAlloc(c, sizeof *a); a->path = full; a->t = nbTicks(&st); fcListAdd(c, aged, a); }
    }
    closedir(d);
    if (aged->count > 1) qsort(aged->items, (size_t)aged->count, sizeof(void*), nbCmpAgedDesc);
    for (i = NB_PCH_KEPT; i < aged->count; i++) nbDeleteTree(c, ((NbAged*)aged->items[i])->path);
}

/* The arguments of a unit that takes the PCH in dir. */
static const char* nbPchUseArgs(FcCtx* c, const char* kind, const char* dir, const char* args) {
    if (streq0(kind, "msvc")) {
        const char* h = nbCombine(c, dir, "fire_pch.h");
        return fcFmt(c, "/Yu\"%s\" /Yl- /FI\"%s\" /Fp\"%s\" %s", h, h, nbCombine(c, dir, "fire_pch.pch"), args);
    }
    if (streq0(kind, "clang")) return fcFmt(c, "-include-pch \"%s\" %s", nbCombine(c, dir, "fire_pch.pch"), args);
    return fcFmt(c, "-include \"%s\" %s", nbCombine(c, dir, "fire_pch.h"), args);
}
/* The command that builds the PCH in dir from the command of a unit (its file, its object and the build folder replaced); out: where it writes the PCH. */
static NbCommand* nbPchBuildCommand(FcCtx* c, const char* kind, const NbCommand* unit, const char* root, const char* workDir, const char* dir, const char* out) {
    const char* h = nbCombine(c, dir, "fire_pch.h");
    const char* args;
    NbCommand* k;
    if (streq0(kind, "msvc")) {
        args = fgReplace(c, unit->args, fcFmt(c, "\"%s\"", unit->source), fcFmt(c, "\"%s\" /Yc\"%s\" /Yl- /FI\"%s\" /Fp\"%s\"", nbCombine(c, dir, "fire_pch.c"), h, h, out));
        args = fgReplace(c, args, fcFmt(c, "\"%s\"", unit->output), fcFmt(c, "\"%s\"", nbCombine(c, dir, "fire_pch.obj")));
        args = fgReplace(c, fgReplace(c, args, fcFmt(c, "/I\"%s\"", root), fcFmt(c, "/I\"%s\"", dir)), fcFmt(c, "/I\"%s\"", workDir), fcFmt(c, "/I\"%s\"", dir));
    } else {
        args = fgReplace(c, unit->args, fcFmt(c, "\"%s\"", unit->source), fcFmt(c, "-x c-header \"%s\"", h));
        args = fgReplace(c, args, fcFmt(c, "\"%s\"", unit->output), fcFmt(c, "\"%s\"", out));
        args = fgReplace(c, fgReplace(c, args, fcFmt(c, "-I\"%s\"", root), fcFmt(c, "-I\"%s\"", dir)), fcFmt(c, "-I\"%s\"", workDir), fcFmt(c, "-I\"%s\"", dir));
    }
    k = nbCommand(c, unit->exe, args);
    return k;
}

/* The precompiled header for the units among `commands` (each NbCommand that compiles a C file - source, output): grouped by the header they include
 * first and their command; a group's PCH is reused, or built when at least two of its units are compiled (prepare: always - `forge prepare-headers`); its
 * units then take it (their arguments; plainArgs keeps the ones without). A dry run plans it: the command that would build it goes before the first unit in
 * `planned`. The log gets one line per PCH (built, reused, why not). */
static void nbPchApply(FcCtx* c, const NbConfig* config, const char* kind, const FgTarget* target, const char* workDir, FcList* commands, bool dryRun, bool prepare,
    FcList* planned, FcBuf* log) {
    const char* root = nbPchNormal(c, fcFullPath(c, ".", workDir));
    const char* why = NULL;
    FcDict* byKey = fcDictNew(c, FC_KEY_STR);
    FcList* groups = fcListNew(c);
    int i, g, candidates = 0;
    bool saidDebug = false;
    if (!nbPchKind(kind) || !commands || commands->count == 0) return;
    for (i = 0; i < commands->count; i++) {
        NbCommand* k = (NbCommand*)commands->items[i];
        FcList* defines;
        const char* header;
        const char* key;
        NbPchGroup* grp;
        if (!k->source || !k->output || k->plainArgs) continue;
        defines = fcListNew(c);
        if (!(header = nbPchUnitHeader(c, k->source, defines))) continue;
        candidates++;
        key = fcFmt(c, "%s\n%s", header, nbPchSignature(c, k, root, workDir));
        if (!(grp = (NbPchGroup*)fcDictGet(byKey, key))) {
            grp = (NbPchGroup*)fcAlloc(c, sizeof *grp);
            grp->header = header;
            grp->signature = nbPchSignature(c, k, root, workDir);
            grp->first = k;
            grp->units = fcListNew(c);
            grp->defines = fcListNew(c);
            fcDictPut(byKey, key, grp);
            fcListAdd(c, groups, grp);
        }
        fcListAdd(c, grp->units, k);
        fcListAdd(c, grp->defines, defines);
    }
    if (candidates < (prepare ? 1 : 2)) return;
    if (!nbPchOn(config, &why)) { fcBufFmt(log, "Precompiled header: off (%s) - the units include the runtime as text.\n", why); return; }
    for (g = 0; g < groups->count; g++) {
        NbPchGroup* grp = (NbPchGroup*)groups->items[g];
        FcList* users = fcListNew(c);
        NbPchScan scan;
        FcSha256 h;
        size_t n = 0;
        uint8_t* data = fbReadFile(grp->header, &n);
        const char* prefix = data ? nbPchPrefix(c, (const char*)data, n) : NULL;
        const char* dir;
        const char* pch;
        int compiled = 0, k;
        bool debug = data && nbIsDebugProgram(data, n);
        free(data);
        if (!prefix) continue;
        /* (msvc: a debug build's /Z7 puts the types of the header into the object of /Yc, which every program would then have to link - not done) */
        if (debug && streq0(kind, "msvc")) {
            if (!saidDebug) fcBufStr(log, "Precompiled header: not for a debug build with msvc - the units include the runtime as text.\n");
            saidDebug = true;
            continue;
        }
        memset(&scan, 0, sizeof scan);
        scan.c = c; scan.root = root; scan.seen = fcDictNew(c, FC_KEY_STR); scan.macros = fcDictNew(c, FC_KEY_STR); scan.files = fcListNew(c);
        nbPchScan(&scan, nbPchNormal(c, nbDirName(c, grp->header)), prefix, strlen(prefix));
        if (scan.outside) { fcBufStr(log, "Precompiled header: not used - the runtime's header includes a file outside the build folder.\n"); continue; }
        /* the units that take it: those whose macros before the header are named by none of the files of the prefix */
        for (i = 0; i < grp->units->count; i++) {
            FcList* defines = (FcList*)grp->defines->items[i];
            NbCommand* u = (NbCommand*)grp->units->items[i];
            bool ok = true;
            int d;
            for (d = 0; d < defines->count && ok; d++) {
                const char* name = (const char*)defines->items[d];
                if (strstr(prefix, name)) ok = false;
                for (k = 0; k < scan.files->count && ok; k++) if (strstr(((NbPchFile*)scan.files->items[k])->text, name)) ok = false;
            }
            if (!ok) continue;
            fcListAdd(c, users, u);
            if (!(u->objKey && (nbFileExists(u->objKey) || (u->objKept && nbFileExists(u->objKept))))) compiled++;
        }
        if (users->count == 0 && !prepare) continue;
        /* the key: the compiler, the command, the prefix and what it includes */
        fcShaInit(&h);
        nbHashStr(c, &h, "fire pch 2");   /* (2: msvc with /Yl- - a PCH of 1 made its units refer to the object of /Yc) */
        nbHashStr(c, &h, target->name);
        nbHashStr(c, &h, kind);
        nbHashStr(c, &h, nbProgramStamp(c, grp->first->exe));
        nbHashStr(c, &h, grp->signature);
        nbHashStr(c, &h, prefix);
        for (k = 0; k < scan.files->count; k++) {
            NbPchFile* f = (NbPchFile*)scan.files->items[k];
            nbHashStr(c, &h, f->rel);
            nbHashText(&h, f->text, f->len);
        }
        dir = nbCombine(c, nbCombine(c, nbCombine(c, nbNativeCacheRoot(c), target->name), "pch"), fcStrN(c, fcShaHex(c, &h), 32));
        pch = nbCombine(c, dir, nbPchFileName(kind));
        if (nbFileExists(nbCombine(c, dir, "broken.txt"))) {
            fcBufFmt(log, "Precompiled header: not used - a unit did not compile with it before (%s) - the units include the runtime as text.\n", nbCombine(c, dir, "broken.txt"));
            continue;
        }
        if (nbFileExists(nbCombine(c, dir, "failed.txt"))) {
            fcBufFmt(log, "Precompiled header: not used - building it failed before (%s) - the units include the runtime as text.\n", nbCombine(c, dir, "failed.txt"));
            continue;
        }
        if (nbFileExists(pch)) {
            if (!dryRun) utimes(dir, NULL);   /* (the newest stay) */
            if (prepare) { fcBufFmt(log, "Precompiled header of the runtime: already there (%.16s).\n", nbFileName(dir)); continue; }
            fcBufFmt(log, "Precompiled header of the runtime: reused for %d units (%.16s).\n", users->count, nbFileName(dir));
        } else {
            NbCommand* build;
            const char* tempPch = fcFmt(c, "%s.%s.tmp", pch, nbGuid(c));
            if (!prepare && compiled < 2) continue;   /* (one unit to compile: the header once either way) */
            build = nbPchBuildCommand(c, kind, grp->first, root, workDir, dir, dryRun ? pch : tempPch);
            if (dryRun) {
                int at = planned ? planned->count : 0;
                if (planned) {
                    for (k = 0; k < planned->count; k++) if (fcListHasPtr(users, planned->items[k]) || planned->items[k] == grp->first) { at = k; break; }
                    fcListInsert(c, planned, at, build);
                }
                fcBufFmt(log, "Precompiled header of the runtime: to be built for %d units (%.16s).\n", users->count, nbFileName(dir));
            } else {
                long long started = nbNowMs();
                NbRunResult run;
                bool written = nbMkdirs(c, dir) && nbPchPut(c, nbCombine(c, dir, "fire_pch.h"), prefix, strlen(prefix));
                for (k = 0; written && k < scan.files->count; k++) {
                    NbPchFile* f = (NbPchFile*)scan.files->items[k];
                    nbMkdirs(c, nbDirName(c, nbCombine(c, dir, f->rel)));
                    written = nbPchPut(c, nbCombine(c, dir, f->rel), f->text, f->len);
                }
                if (written && streq0(kind, "msvc")) { const char* t = "/* the precompiled header of the runtime (forge, build/pch.c) */\n"; written = nbPchPut(c, nbCombine(c, dir, "fire_pch.c"), t, strlen(t)); }
                if (!written) { fcBufFmt(log, "Precompiled header: not used - its folder cannot be written (%s) - the units include the runtime as text.\n", dir); continue; }
                nbLogCommand(log, build->exe, build->args);
                run = nbRun(build->exe, build->args, workDir);
                nbTimeLine("precompiled header: %lld ms (cpu %lld ms)", run.ms, run.cpuMs);
                /* (the messages only when it was built: those of a failed build go to failed.txt - an "error" in the log would fail a build that
                 * went right without the header, MSBuild reads them) */
                if (run.ok && run.text && run.len && !nbBrief) fcBufPut(log, run.text, run.len);
                /* (the file the command wrote under its temporary name: in place) */
                if (run.ok && (!nbFileExists(tempPch) || rename(tempPch, pch) != 0)) run.ok = false;
                remove(tempPch);
                if (!run.ok) {
                    nbWriteBytes(c, nbCombine(c, dir, "failed.txt"), run.text ? run.text : "", run.text ? run.len : 0);
                    free(run.text);
                    fcBufFmt(log, "Precompiled header: building it failed - the units include the runtime as text (%s).\n", nbCombine(c, dir, "failed.txt"));
                    continue;
                }
                free(run.text);
                fcBufFmt(log, "Precompiled header of the runtime: built in %lld ms (%.16s)%s.\n", nbNowMs() - started, nbFileName(dir),
                    prepare ? "" : fcFmt(c, ", used by %d units", users->count));
                nbPchTrim(c, nbDirName(c, dir));
            }
        }
        for (i = 0; i < users->count; i++) {
            NbCommand* u = (NbCommand*)users->items[i];
            u->plainArgs = u->args;
            u->args = nbPchUseArgs(c, kind, dir, u->args);
            u->pchDir = dir;
        }
    }
}

/* ---- `forge prepare-headers`: the precompiled headers built ahead (spark's first start, tools/spark/app/Prepare.fire) ----
 * Small programs of the common shapes (the prefix of the runtime's header depends on what a program uses: exceptions, threads, ...) are generated and split
 * for the toolchain of the machine (or --toolchain, -t), and only the PCH of their units is built - for a normal build and a quick one (--no-quick: only
 * the normal one). Files given are taken instead of the built-in programs. Nothing to do (FIRE_PCH=0, a toolchain without PCH, no compiler): exit 0. */
static const char* const nbPchProbes[][2] = {
    /* (the program of the template Terminal) */
    { "hello", "print(\"Hello, World!\")\n" },
    /* (classes, a list, an exception: FIRE_EXCEPTIONS) */
    { "classes", "class Item {\n    public string Name\n    construct(string name) { this.Name = name }\n}\nvar items = new List<Item>()\nitems.Add(new Item(\"a\"))\n"
        "try {\n    if (items.Count > 1) { throw new Exception(\"many\") }\n} catch (Exception e) { print(e.Message) }\nforeach (i in items) { print(i.Name) }\n" },
};
static int nbPrepareHeadersMain(int argc, char** argv, const char* prelude, const char* storeRoot) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    const char* targetName = NULL;
    const char* toolchainName = NULL;
    bool quick = true;
    FcList* files;
    FcList* names;
    const char* temp;
    const char* why = NULL;
    volatile int result = 0;
    int i, step = 0, steps;
    fcCtxInit(c);
    files = fcListNew(c);
    names = fcListNew(c);
    for (i = 2; i < argc; i++) {
        const char* a = argv[i];
        if ((streq0(a, "-t") || streq0(a, "--target")) && i + 1 < argc) targetName = argv[++i];
        else if (streq0(a, "--toolchain") && i + 1 < argc) toolchainName = argv[++i];
        else if (streq0(a, "--no-quick")) quick = false;
        else if (a[0] == '-') { fprintf(stderr, "usage: forge prepare-headers [--toolchain <name>] [-t <target>] [--no-quick] [<file.fire>...]\n"); fcCtxFree(c); return 2; }
        else { fcListAdd(c, files, (void*)fcFullPath(c, ".", a)); fcListAdd(c, names, (void*)nbFileName(a)); }
    }
    if (!nbPchOn(NULL, &why)) { printf("Precompiled headers: off (%s) - nothing to prepare.\n", why); fcCtxFree(c); return 0; }
    temp = fcFmt(c, "%sfire-pch-%s", nbTempPath(c), nbGuid(c));
    nbMkdirs(c, temp);
    if (files->count == 0)
        for (i = 0; i < (int)(sizeof nbPchProbes / sizeof nbPchProbes[0]); i++) {
            const char* path = nbCombine(c, temp, fcFmt(c, "%s.fire", nbPchProbes[i][0]));
            nbWriteBytes(c, path, nbPchProbes[i][1], strlen(nbPchProbes[i][1]));
            fcListAdd(c, files, (void*)path);
            fcListAdd(c, names, (void*)nbPchProbes[i][0]);
        }
    steps = files->count * (quick ? 2 : 1);
    FC_TRY(c) {
        NbConfig* probe = nbConfigNew(c);
        const FgTarget* target = nbResolveTarget(c, probe, targetName);
        NbToolchain* toolchain = nbResolveToolchain(c, probe, target, toolchainName, NB_PURPOSE_BUILD);
        const char* kind = nbKind(toolchain);
        if (!nbPchKind(kind)) printf("Precompiled headers: the toolchain '%s' has none - nothing to prepare.\n", kind);
        else if (!nbFind(c, toolchain)) printf("Precompiled headers: the compiler '%s' was not found - nothing to prepare.\n", nbEffectiveCompiler(toolchain));
        else {
            int f, q;
            for (f = 0; f < files->count; f++)
                for (q = 0; q < (quick ? 2 : 1); q++) {
                    NbConfig* config = nbConfigNew(c);
                    NbBuild b;
                    NbResult r;
                    FcList* lines;
                    int k;
                    config->split = FG_SPLIT_ON;
                    config->quick = q == 1 ? 0 : -1;
                    memset(&b, 0, sizeof b);
                    b.path = (const char*)files->items[f]; b.prelude = prelude; b.storeRoot = storeRoot; b.mode = -1; b.pchOnly = true;
                    printf("Preparing the precompiled headers: %d%% (%s, %s, %s)\n", step * 100 / steps, kind, q == 1 ? "quick" : "normal", (const char*)names->items[f]);
                    fflush(stdout);
                    step++;
                    c->collecting = true;
                    r = nbBuild(c, &b, config, target, toolchain, nbCombine(c, temp, "probe"));
                    c->collecting = false;
                    lines = fgSplit(c, r.log ? r.log : "", '\n');
                    for (k = 0; k < lines->count; k++) if (fcStartsWith((const char*)lines->items[k], "Precompiled header")) printf("  %s\n", (const char*)lines->items[k]);
                    if (!r.ok) { printf("  %s\n", r.error ? r.error : "failed"); result = 1; }
                }
            printf("Preparing the precompiled headers: 100%% - in %s\n", nbCombine(c, nbCombine(c, nbNativeCacheRoot(c), target->name), "pch"));
        }
    } FC_CATCH(c) {
        c->collecting = false;
        printf("Precompiled headers: %s\n", c->err.message ? c->err.message : "failed");
        result = 1;
    } FC_END_TRY;
    nbDeleteTree(c, temp);
    fflush(stdout);
    fcCtxFree(c);
    return result;
}
