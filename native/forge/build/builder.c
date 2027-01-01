/* native/forge/build/builder.c - the native builder: a program becomes C (gen/), its files are written with those of the runtime, the compiler of the
 * toolchain builds them. Here is the build with linkage "source" (nbBuild), the C compiled in several units side by side, the cache of whole programs, the quick
 * build (`--quick`), the natives in C++ of a program whose toolchain has only a C compiler, the Win32 resources and the ESP8266 project. The files of the
 * runtime are read from the folder native/ (FIRE_NATIVE_ROOT, else next to the tables). Linkage static and shared: build/linkage.c; plugin: build/plugin.c;
 * the version info and the icon of a Windows program: build/peres.c; the disk image of bios16: build/bootimage.c. */

/* (build/stats.c) */
static const char* nsMapOptions(FcCtx* c, const char* kind, const char* map);
static const char* nsMapFileOf(FcCtx* c, const char* exe);
static void nbWriteStats(FcCtx* c, const FgTarget* target, const char* exe, const char* workDir, const char* cFile, const char* mapFile, FcList* funcs, FcBuf* log);
static void nbWriteStatsFrom(FcCtx* c, const FgTarget* target, const char* exe, const char* workDir, const char* cFile, const char* mapFile, const char* objFile, const char* toolchain, FcList* funcs, FcBuf* log);

/* ---- the quick build (`--quick`) ---- */
/* The level of `--quick` / `--quick=<level>`: 0 or 1 (`0`, `1`, `O0`, `O1`, `-O0`, `-O1`); -1: not a level. */

static int nbQuickParseLevel(const char* text) {
    const char* t = text ? text : "";
    size_t n;
    while (*t == ' ' || *t == '\t') t++;
    n = strlen(t);
    while (n > 0 && (t[n - 1] == ' ' || t[n - 1] == '\t')) n--;
    while (n > 0 && *t == '-') { t++; n--; }
    while (n > 0 && (*t == 'O' || *t == 'o')) { t++; n--; }
    if (n == 0 || (n == 1 && *t == '0')) return 0;
    if (n == 1 && *t == '1') return 1;
    return -1;
}
/* The optimisation flag of a quick build with this toolchain kind (NULL: the kind keeps its own). */
static const char* nbQuickFlag(const char* kind, int level) {
    if (streq0(kind, "gcc") || streq0(kind, "clang") || streq0(kind, "emscripten")) return level == 0 ? "-O0" : "-O1";
    if (streq0(kind, "msvc")) return level == 0 ? "/Od" : "/O1";
    return NULL;
}
static bool nbQuickSplits(const char* kind) { return fgSplitAutoToolchain(kind); }
/* The split mode of a build: a quick build with a toolchain that splits is split, every other build keeps the configuration's mode. */
static int nbQuickSplitOf(const NbConfig* k, const char* kind) { return k->quick >= 0 && nbQuickSplits(kind) ? FG_SPLIT_ON : k->split; }
static NbToolchain* nbQuickApply(FcCtx* c, NbToolchain* t, int level) {
    const char* flag = nbQuickFlag(nbKind(t), level);
    NbToolchain* copy;
    if (!flag || streq0(t->optimization, flag)) return t;
    copy = nbCopy(c, t);
    copy->optimization = flag;
    return copy;
}
static const char* nbQuickLabel(FcCtx* c, int level, const char* kind) {
    const char* flag;
    if (!kind) return fcFmt(c, "Quick build (-O%d, split)", level);
    flag = nbQuickFlag(kind, level);
    if (!flag) return fcFmt(c, "Quick build (%s: like a normal build)", kind);
    return nbQuickSplits(kind) ? fcFmt(c, "Quick build (%s, split)", flag) : fcFmt(c, "Quick build (%s, one file)", flag);
}
static const char* nbQuickLogLine(FcCtx* c, int level, const char* kind) {
    if (!nbQuickFlag(kind, level))
        return fcFmt(c, "%s: the toolchain '%s' keeps its optimisation and builds one file (only gcc, clang, Emscripten and msvc build quicker).", nbQuickLabel(c, level, kind), kind);
    return fcFmt(c, "%s: a test build, not a release - the C compiler with %s%s; the natives of the packages keep their optimisation.", nbQuickLabel(c, level, kind),
        nbQuickFlag(kind, level), nbQuickSplits(kind) ? ", the program in units built side by side" : "");
}

/* ---- the direction ---- */
/* Whether the optimisation setting asks for the small-program profile ("size", or -Os). */
static bool nbIsSizeProfile(const char* o) { return o && (fcAsciiIEq(o, "size") || streq0(o, "-Os")); }
/* OptimizeOf (without a project): `--optimize`, then fire.native.json, then the target's. 0 speed, 1 size */
static int nbOptimizeOf(const NbConfig* k, const FgTarget* target) {
    if (k && k->optimizeFromCommandLine && k->optimize >= 0) return k->optimize;
    if (k && k->optimize >= 0) return k->optimize;
    return target->optimize;
}
/* StrippingOf (without a project) */
static int nbStrippingOf(const NbConfig* k) { return k->stripping; }
/* The toolchain with the flags of the direction: size is the small-program profile ("size"); speed keeps a flag of its own and otherwise is the default of the kind. */
static NbToolchain* nbWithDirection(FcCtx* c, NbToolchain* t, int direction) {
    const char* k = nbKind(t);
    const char* flags;
    NbToolchain* copy;
    if (streq0(k, "files") || streq0(k, "custom")) return t;
    flags = direction == 1 ? "size" : !nbIsSizeProfile(t->optimization) && t->optimization ? t->optimization : nbIsWatcom(k) ? "-Ot" : NULL;
    if ((flags == NULL && t->optimization == NULL) || (flags && t->optimization && streq0(flags, t->optimization))) return t;
    copy = nbCopy(c, t);
    copy->optimization = flags;
    return copy;
}

/* ---- the files of a build (NativeRuntimeFiles, PackageHeaders) ---- */
static const char* nbNativeRoot = "native";   /* the folder native/ of the repository (set by main) */
static bool nbMkdirs(FcCtx* c, const char* dir) {
    char* p = (char*)fcStr(c, dir);
    size_t i;
    for (i = 1; p[i]; i++)
        if (p[i] == '/') { p[i] = 0; mkdir(p, 0777); p[i] = '/'; }
    return mkdir(p, 0777) == 0 || nbDirExists(p);
}
static bool nbWriteBytes(FcCtx* c, const char* path, const void* data, size_t n) {
    FILE* f;
    nbMkdirs(c, nbDirName(c, path));
    if (!(f = fopen(path, "wb"))) return false;
    if (n) fwrite(data, 1, n, f);
    fclose(f);
    return true;
}
static bool nbCopyFile(FcCtx* c, const char* from, const char* to) {
    size_t n = 0;
    uint8_t* data = fbReadFile(from, &n);
    bool ok;
    if (!data) return false;
    ok = nbWriteBytes(c, to, data, n);
    free(data);
    return ok;
}
/* The files below dir (relative, `/`-separated, sorted ordinally); recursive: with the folders below it. */
static void nbListFiles(FcCtx* c, const char* dir, const char* rel, bool recursive, FcList* out) {
    DIR* d = opendir(dir);
    struct dirent* e;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        const char* full;
        const char* name;
        if (streq0(e->d_name, ".") || streq0(e->d_name, "..")) continue;
        full = nbCombine(c, dir, e->d_name);
        name = *rel ? fcFmt(c, "%s/%s", rel, e->d_name) : fcStr(c, e->d_name);
        if (nbFileExists(full)) fcListAdd(c, out, (void*)name);
        else if (recursive && nbDirExists(full)) nbListFiles(c, full, name, true, out);
    }
    closedir(d);
}
static FcList* nbSortedFiles(FcCtx* c, const char* dir, bool recursive) {
    FcList* l = fcListNew(c);
    nbListFiles(c, dir, "", recursive, l);
    if (l->count > 1) qsort(l->items, (size_t)l->count, sizeof(void*), fcCmpOrdinal);
    return l;
}
/* The files of the runtime: (name in the build folder, file under native/) - fire_rt.h, fire_rt_cpp.hpp, fire_json.h, fire_debug.h, cc/<name>.h, abi/<all>, platform/<folders>/<name>.hpp/.h/.asm */
typedef struct NbResource { const char* name; const char* file; } NbResource;
static FcList* nbResources(FcCtx* c) {
    FcList* r;
    FcList* files;
    int i;
    static const char* const runtime[] = { "fire_rt.h", "fire_rt_cpp.hpp", "fire_json.h", "fire_debug.h" };
#define NB_RES(n, f) do { NbResource* x_ = (NbResource*)fcAlloc(c, sizeof *x_); x_->name = (n); x_->file = (f); fcListAdd(c, r, x_); } while (0)
    r = fcListNew(c);
    for (i = 0; i < 4; i++) NB_RES(runtime[i], nbCombine(c, nbCombine(c, nbNativeRoot, "runtime"), runtime[i]));
    files = nbSortedFiles(c, nbCombine(c, nbNativeRoot, "runtime/cc"), false);
    for (i = 0; i < files->count; i++) if (fcEndsWith((const char*)files->items[i], ".h")) NB_RES(fcFmt(c, "cc/%s", (const char*)files->items[i]), nbCombine(c, nbCombine(c, nbNativeRoot, "runtime/cc"), (const char*)files->items[i]));
    files = nbSortedFiles(c, nbCombine(c, nbNativeRoot, "abi"), false);
    for (i = 0; i < files->count; i++) NB_RES(fcFmt(c, "abi/%s", (const char*)files->items[i]), nbCombine(c, nbCombine(c, nbNativeRoot, "abi"), (const char*)files->items[i]));
    files = nbSortedFiles(c, nbCombine(c, nbNativeRoot, "platform"), true);
    for (i = 0; i < files->count; i++) {
        const char* f = (const char*)files->items[i];
        if (fcEndsWith(f, ".hpp") || fcEndsWith(f, ".h") || fcEndsWith(f, ".asm")) NB_RES(fcFmt(c, "platform/%s", f), nbCombine(c, nbCombine(c, nbNativeRoot, "platform"), f));
    }
#undef NB_RES
    return r;
}
static void nbWriteResource(FcCtx* c, const NbResource* res, const char* directory) { nbCopyFile(c, res->file, nbCombine(c, directory, res->name)); }
/* The package and the packages its header includes (`#include "../std/..."`), recursively. */
static FcList* nbPackageClosure(FcCtx* c, const char* platform) {
    FcList* result = fcListNew(c);
    FcList* work = fcListNew(c);
    FcList* res = nbResources(c);
    int i;
    fcListAdd(c, work, (void*)platform);
    while (work->count > 0) {
        const char* package = (const char*)work->items[--work->count];
        const char* prefix = fcFmt(c, "platform/%s/", package);
        bool any = false;
        if (fcListHasStr(result, package)) continue;
        for (i = 0; i < res->count; i++) if (fcStartsWith(((NbResource*)res->items[i])->name, prefix)) { any = true; break; }
        if (!any) continue;   /* a package of your own, supplied by the target configuration */
        fcListAdd(c, result, (void*)package);
        for (i = 0; i < res->count; i++) {
            NbResource* x = (NbResource*)res->items[i];
            size_t n = 0;
            char* text;
            const char* p;
            if (!fcStartsWith(x->name, prefix) || !(text = (char*)fbReadFile(x->file, &n))) continue;
            text = (char*)realloc(text, n + 1);
            text[n] = 0;
            /* #include\s+"\.\./([A-Za-z0-9_\-]+)/ */
            for (p = text; (p = strstr(p, "#include")) != NULL;) {
                const char* q = p + 8;
                const char* s;
                p = q;
                if (!isspace((unsigned char)*q)) continue;
                while (isspace((unsigned char)*q)) q++;
                if (strncmp(q, "\"../", 4) != 0) continue;
                q += 4;
                s = q;
                while (isalnum((unsigned char)*q) || *q == '_' || *q == '-') q++;
                if (q > s && *q == '/') fcListAdd(c, work, (void*)fcStrN(c, s, (size_t)(q - s)));
            }
            free(text);
        }
    }
    return result;
}
/* The headers of the installed packages into pkg/<import>/ - an include of a header of a package it uses goes to ../<import>/, one of the
 * platform to ../../platform/. */
static void nbPackageHeadersWriteTo(FcCtx* c, FcStore* store, FcDict* instImports, const char* directory) {
    FcList* byImport = fcListNew(c);
    int i, k, m;
    if (!store->loaded) fcStoreLoad(c, store);
    for (i = 0; i < store->imports->count; i++) {
        FgInstImport* x = fgInstalledImport(c, instImports, (FcPkgImport*)store->imports->items[i]);
        bool seen = false;
        if (!x->native || x->native->headers->count == 0) continue;
        for (k = 0; k < byImport->count && !seen; k++) if (fcAsciiIEq(((FgInstImport*)byImport->items[k])->name, x->name)) seen = true;
        if (!seen) fcListAdd(c, byImport, x);
    }
    for (i = 0; i < byImport->count; i++) {
        FgInstImport* imp = (FgInstImport*)byImport->items[i];
        FcDict* own = fcDictNew(c, FC_KEY_STR);
        FcDict* others = fcDictNew(c, FC_KEY_STR);
        const char* dir = nbCombine(c, nbCombine(c, directory, "pkg"), imp->name);
        for (k = 0; k < imp->native->headers->count; k++) fcSetAdd(own, fgFileNameOf(c, (const char*)imp->native->headers->items[k]));
        for (k = 0; k < imp->native->uses->count; k++) {
            FgNativeUse* use = (FgNativeUse*)imp->native->uses->items[k];
            for (m = 0; m < byImport->count; m++) {
                FgInstImport* other = (FgInstImport*)byImport->items[m];
                int h;
                if (!fcAsciiIEq(other->name, use->import)) continue;
                for (h = 0; h < other->native->headers->count; h++) {
                    const char* name = fgFileNameOf(c, (const char*)other->native->headers->items[h]);
                    if (!fcDictHas(others, name)) fcDictPut(others, name, (void*)fcFmt(c, "../%s/%s", other->name, name));
                }
                break;
            }
        }
        nbMkdirs(c, dir);
        for (k = 0; k < imp->native->headers->count; k++) {
            const char* h = (const char*)imp->native->headers->items[k];
            const char* text = fgReadText(c, fgPkgFile(c, imp->dir, h));
            FcBuf out = {0};
            const char* p;
            if (!text) continue;
            fcBufStr(&out, "");
            /* ^([ \t]*#[ \t]*include[ \t]+")([^"\r\n]+)(") per line */
            for (p = text; *p;) {
                const char* e = strchr(p, '\n');
                const char* end = e ? e : p + strlen(p);
                const char* q = p;
                const char* g1end;
                const char* g2;
                bool match = false;
                while (q < end && (*q == ' ' || *q == '\t')) q++;
                if (q < end && *q == '#') {
                    q++;
                    while (q < end && (*q == ' ' || *q == '\t')) q++;
                    if (end - q >= 7 && strncmp(q, "include", 7) == 0) {
                        const char* sp = q + 7;
                        q = sp;
                        while (q < end && (*q == ' ' || *q == '\t')) q++;
                        if (q > sp && q < end && *q == '"') {
                            g1end = q + 1;
                            g2 = g1end;
                            while (g2 < end && *g2 != '"' && *g2 != '\r') g2++;
                            if (g2 > g1end && g2 < end && *g2 == '"') {
                                const char* inc = fcStrN(c, g1end, (size_t)(g2 - g1end));
                                const char* name = fgFileNameOf(c, inc);
                                const char* path;
                                match = true;
                                if (fcDictHas(own, name)) fcBufPut(&out, p, (size_t)(end - p));
                                else if ((path = (const char*)fcDictGet(others, name)) != NULL) { fcBufPut(&out, p, (size_t)(g1end - p)); fcBufStr(&out, path); fcBufPut(&out, g2, (size_t)(end - g2)); }
                                else if (fcStartsWith(inc, "platform/")) { fcBufPut(&out, p, (size_t)(g1end - p)); fcBufStr(&out, "../../"); fcBufStr(&out, inc); fcBufPut(&out, g2, (size_t)(end - g2)); }
                                else fcBufPut(&out, p, (size_t)(end - p));
                            }
                        }
                    }
                }
                if (!match) fcBufPut(&out, p, (size_t)(end - p));
                if (!e) break;
                fcBufChar(&out, '\n');
                p = e + 1;
            }
            {
                const char* t = fcBufDone(c, &out);
                FcBuf u = {0};
                fcBufStr(&u, "");
                fcOut8(&u, t);   /* (File.WriteAllText: UTF-8 without a BOM) */
                nbWriteBytes(c, nbCombine(c, dir, fgFileNameOf(c, h)), u.p, u.len);
                fcBufFree(&u);
            }
        }
    }
}
/* Writes fire_rt.h (with fire_rt_cpp.hpp, fire_json.h, fire_debug.h), cc/, abi/, the headers of the packages and the platform package (with
 * the packages it includes) into directory. */
static void nbRuntimeFilesWriteTo(FcCtx* c, FcStore* store, FcDict* instImports, const char* directory, const char* platform) {
    FcList* res = nbResources(c);
    FcList* wanted;
    int i, k;
    nbMkdirs(c, directory);
    for (i = 0; i < res->count; i++) {
        NbResource* x = (NbResource*)res->items[i];
        if (streq0(x->name, "fire_rt.h") || streq0(x->name, "fire_rt_cpp.hpp") || streq0(x->name, "fire_json.h") || streq0(x->name, "fire_debug.h")) nbWriteResource(c, x, directory);
    }
    for (i = 0; i < res->count; i++) if (fcStartsWith(((NbResource*)res->items[i])->name, "cc/")) nbWriteResource(c, (NbResource*)res->items[i], directory);
    for (i = 0; i < res->count; i++) if (fcStartsWith(((NbResource*)res->items[i])->name, "abi/")) nbWriteResource(c, (NbResource*)res->items[i], directory);
    nbPackageHeadersWriteTo(c, store, instImports, directory);
    wanted = nbPackageClosure(c, platform);
    for (k = 0; k < wanted->count; k++) {
        const char* prefix = fcFmt(c, "platform/%s/", (const char*)wanted->items[k]);
        for (i = 0; i < res->count; i++) if (fcStartsWith(((NbResource*)res->items[i])->name, prefix)) nbWriteResource(c, (NbResource*)res->items[i], directory);
    }
}
static void nbCopyDirectory(FcCtx* c, const char* source, const char* target) {
    FcList* files = nbSortedFiles(c, source, true);
    int i;
    nbMkdirs(c, target);
    for (i = 0; i < files->count; i++) nbCopyFile(c, nbCombine(c, source, (const char*)files->items[i]), nbCombine(c, target, (const char*)files->items[i]));
}
static bool nbWriteText(FcCtx* c, const char* path, const char* fc8) {
    FcBuf u = {0};
    bool ok;
    fcBufStr(&u, "");
    fcOut8(&u, fc8);
    ok = nbWriteBytes(c, path, u.p, u.len);
    fcBufFree(&u);
    return ok;
}
/* WriteFiles: cpp as fileName into directory with everything it includes (a package of your own is copied from the target's platformPath). */
static const char* nbWriteFiles(FcCtx* c, FcStore* store, FcDict* instImports, const char* directory, const char* cpp, const FgTarget* target, const char* fileName,
    const char* configDirectory, const char* natives, FcList* units) {
    const char* path = nbCombine(c, directory, fileName);
    const char* nativesPath = nbCombine(c, directory, "fire_natives.cpp");
    int i;
    nbMkdirs(c, directory);
    nbWriteText(c, path, cpp);
    /* (a split program: its header and its other units next to it - unit 0 is cpp) */
    if (units) for (i = 0; i < units->count; i++) { FgSplitUnit* u = (FgSplitUnit*)units->items[i]; if (u->kind != SUK_Runtime) fgSplitUnitWrite(u, nbCombine(c, directory, u->name), nbWriteText, c); }
    if (natives) nbWriteText(c, nativesPath, natives);
    else if (nbFileExists(nativesPath)) remove(nativesPath);   /* (of an earlier build into the same folder) */
    nbRuntimeFilesWriteTo(c, store, instImports, directory, target->platform);
    if (target->platformPath && *target->platformPath) {
        const char* custom = target->platformPath;
        const char* source = nbIsRooted(custom) || !configDirectory ? custom : nbCombine(c, configDirectory, custom);
        if (!nbDirExists(source)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "native-config: the platform folder '%s' of target '%s' does not exist", source, target->name));
        nbCopyDirectory(c, source, nbCombine(c, nbCombine(c, directory, "platform"), target->platform));
    }
    return path;
}

/* ---- running a tool (Run) ---- */
/* Splits the arguments of a command line on POSIX: quotes and backslashes as on Windows, so that one command line means the same everywhere. */
static char** nbSplitArguments(const char* s, int* count) {
    size_t n = strlen(s);
    char** argv = (char**)calloc(n / 2 + 3, sizeof(char*));
    char* cur = (char*)malloc(n + 1);
    int argc = 0;
    size_t i = 0, len;
    if (!argv || !cur) fbOutOfMemory();
    while (i < n) {
        bool quoted = false;
        while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
        if (i >= n) break;
        len = 0;
        while (i < n) {
            char ch = s[i];
            if (ch == '\\') {
                size_t b = 0, k;
                while (i < n && s[i] == '\\') { b++; i++; }
                if (i < n && s[i] == '"') {
                    for (k = 0; k < b / 2; k++) cur[len++] = '\\';
                    if (b % 2 == 1) { cur[len++] = '"'; i++; }
                } else for (k = 0; k < b; k++) cur[len++] = '\\';
                continue;
            }
            if (ch == '"') {
                if (quoted && i + 1 < n && s[i + 1] == '"') { cur[len++] = '"'; i += 2; continue; }
                quoted = !quoted; i++; continue;
            }
            if ((ch == ' ' || ch == '\t') && !quoted) break;
            cur[len++] = ch;
            i++;
        }
        cur[len] = 0;
        argv[argc] = (char*)malloc(len + 1);
        if (!argv[argc]) fbOutOfMemory();
        memcpy(argv[argc++], cur, len + 1);
    }
    free(cur);
    *count = argc;
    return argv;
}
#ifndef _WIN32
extern char** environ;
#endif
typedef struct NbRunResult { bool ok; char* text; size_t len; long long ms, cpuMs; bool cached; } NbRunResult;   /* text: malloc'd, stdout then stderr; ms: wall, cpuMs: the CPU time of the tool (user + system, -1: not known) */
/* the milliseconds of the log (Stopwatch) */
static long long nbNowMs(void) { struct timeval tv; gettimeofday(&tv, NULL); return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000; }
/* The time of each phase and each compiler of a build on the error output, `[build-times] what: N ms` (docs/spec/NATIVE_BACKEND.md): with FIRE_BUILD_TIMES=1, or a verbose build */
/* `--verbose` (FIRE_BUILD_VERBOSE=1): the log has the command line of every tool and all it said */
static bool nbVerbose(void) { const char* v = getenv("FIRE_BUILD_VERBOSE"); return v && *v && !streq0(v, "0"); }
static bool nbTimes(void) { const char* v = getenv("FIRE_BUILD_TIMES"); return v && *v ? !streq0(v, "0") : nbVerbose(); }
static void nbTimeLine(const char* fmt, ...) {
    va_list ap;
    char line[1024];
    if (!nbTimes()) return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    fprintf(stderr, "[build-times] %s\n", line);
    fflush(stderr);
}
/* the program as Process.Start finds it: a path as it is, a name on the PATH of this process */
static char* nbResolveExe(const char* exe) {
    const char* path;
    const char* p;
#ifdef _WIN32
    if (exe) return fwResolveExe(exe);
#endif
    if (strchr(exe, '/')) return strdup(exe);
    path = getenv("PATH");
    for (p = path ? path : ""; p && *p;) {
        const char* e = strchr(p, ':');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n > 0) {
            char* cand = (char*)malloc(n + strlen(exe) + 2);
            if (!cand) fbOutOfMemory();
            memcpy(cand, p, n);
            cand[n] = '/';
            strcpy(cand + n + 1, exe);
            if (access(cand, X_OK) == 0 && nbFileExists(cand)) return cand;
            free(cand);
        }
        p = e ? e + 1 : NULL;
    }
    return NULL;
}
/* Runs a tool of the build in workDir: its output and errors (in that order), and whether it ended with 0. A rooted program puts its folder first in the PATH
 * (a portable toolchain finds its other programs there); Open Watcom gets WATCOM, INCLUDE, EDPATH. Thread-safe: no allocation in the context. */
/* the log of a build that shows it as it runs (publish, `build --all`): every tool's command and the lines of its output as it runs (NULL: none) */
static void (*nbMonitorLine)(const char* text, size_t n);
static NbRunResult nbRunCore(const char* exe, const char* arguments, const char* workDir);
static NbRunResult nbRunStored(const char* exe, const char* arguments, const char* workDir);
static NbRunResult nbRun(const char* exe, const char* arguments, const char* workDir) {
    NbRunResult r;
    size_t i, start;
    if (!nbMonitorLine || !nbVerbose()) return nbRunStored(exe, arguments, workDir);   /* (what failed comes with the log of the build) */
    {
        size_t n = strlen(exe) + strlen(arguments) + 2;
        char* line = (char*)malloc(n);
        if (!line) fbOutOfMemory();
        snprintf(line, n, "%s %s", exe, arguments);
        nbMonitorLine(line, strlen(line));
        free(line);
    }
    r = nbRunStored(exe, arguments, workDir);
    for (i = start = 0; r.text && i <= r.len; i++)
        if (i == r.len || r.text[i] == '\n') { if (i > start || i < r.len) nbMonitorLine(r.text + start, i - start); start = i + 1; }
    return r;
}
#ifdef _WIN32
/* Windows: CreateProcess (fwRun, win32.h); the PATH and Open Watcom's variables as below, with ';' */
static NbRunResult nbRunCore(const char* exe, const char* arguments, const char* workDir) {
    NbRunResult r = { false, NULL, 0, 0, -1 };
    long long started = nbNowMs();
    FcBuf out = {0}, err = {0};
    char* env[6] = { NULL, NULL, NULL, NULL, NULL, NULL };
    int n = 0, code, i;
    const char* slash = strrchr(exe, '/');
    const char* back = strrchr(exe, '\\');
    char* found;
    if (back && (!slash || back > slash)) slash = back;
    fcBufStr(&out, "");
    fcBufStr(&err, "");
    if (slash && slash != exe && (exe[0] == '/' || (exe[0] && exe[1] == ':'))) {
        const char* old = getenv("PATH");
        size_t dl = (size_t)(slash - exe);
        char root[4096], probe[4200];
        env[n] = (char*)malloc(dl + strlen(old ? old : "") + 8);
        if (!env[n]) fbOutOfMemory();
        sprintf(env[n], "PATH=%.*s;%s", (int)dl, exe, old ? old : "");
        n++;
        /* (Open Watcom: WATCOM, INCLUDE, EDPATH) */
        snprintf(root, sizeof root, "%.*s", (int)dl, exe);
        fwSlashes(root);
        if ((slash = strrchr(root, '/')) != NULL) {
            root[slash - root] = 0;
            snprintf(probe, sizeof probe, "%s/h/stdio.h", root);
            if (nbFileExists(probe)) {
                env[n] = (char*)malloc(8300); if (!env[n]) fbOutOfMemory(); snprintf(env[n], 8300, "WATCOM=%s", root); n++;
                env[n] = (char*)malloc(8300); if (!env[n]) fbOutOfMemory(); snprintf(env[n], 8300, "INCLUDE=%s/h;%s/h/nt", root, root); n++;
                env[n] = (char*)malloc(8300); if (!env[n]) fbOutOfMemory(); snprintf(env[n], 8300, "EDPATH=%s/eddat", root); n++;
            }
        }
    }
    {
        /* (Windows ends a command line at 32 767 characters: a long one of msvc's tools - the link of a program in units with its libraries - goes into a response
         * file, `cl @file`, which they read as their command line) */
        const char* base = exe;
        char* rsp = NULL;
        const char* run = arguments;
        FcBuf at = {0};
        for (i = 0; exe[i]; i++) if (exe[i] == '/' || exe[i] == '\\') base = exe + i + 1;
        if (strlen(arguments) > 30000 && (_stricmp(base, "cl.exe") == 0 || _stricmp(base, "cl") == 0 || _stricmp(base, "link.exe") == 0 || _stricmp(base, "lib.exe") == 0)) {
            static volatile LONG serial;
            FILE* f = NULL;
            wchar_t* wide;
            size_t n = strlen(workDir ? workDir : ".") + 64;
            rsp = (char*)malloc(n);
            if (!rsp) fbOutOfMemory();
            snprintf(rsp, n, "%s/fire_args_%lu_%ld.rsp", workDir ? workDir : ".", (unsigned long)GetCurrentProcessId(), (long)InterlockedIncrement(&serial));
            /* (UTF-16 with its mark: any other file is read in the code page) */
            wide = fwWide(arguments);
            if (wide && (f = fopen(rsp, "wb")) != NULL && fwrite("\xFF\xFE", 1, 2, f) == 2 && fwrite(wide, sizeof(wchar_t), wcslen(wide), f) == wcslen(wide) && fclose(f) == 0) {
                fcBufFmt(&at, "@\"%s\"", rsp);
                run = at.p;
            } else { if (f) fclose(f); free(rsp); rsp = NULL; }
            free(wide);
        }
        code = fwRunTimed(exe, run, workDir, (const char* const*)env, &out, &err, &r.cpuMs);
        if (rsp) { remove(rsp); free(rsp); }
        fcBufFree(&at);
    }
    r.ms = nbNowMs() - started;
    if (code == -1 && (found = fwResolveExe(exe)) == NULL) fcBufFmt(&out, "Could not run '%s': No such file or directory\n", exe);
    else if (code == -1) free(found);
    r.ok = code == 0;
    fcBufPut(&out, err.p, err.len);
    fwFromCodePage(&out);
    r.text = out.p;
    r.len = out.len;
    fcBufFree(&err);
    for (i = 0; i < n; i++) free(env[i]);
    return r;
}
#else
/* From the pipes of a tool to the end of this process's writing ends: a tool another thread starts in between would inherit them, and the end of the first one's
 * output would only come when that other one is done (a small unit of spark waited 5 minutes for the largest module, its place among the jobs empty). */
static pthread_mutex_t nbForkLock = PTHREAD_MUTEX_INITIALIZER;
static NbRunResult nbRunCore(const char* exe, const char* arguments, const char* workDir) {
    NbRunResult r = { false, NULL, 0, 0, -1 };
    long long started = nbNowMs();
    int argc = 0, i, outPipe[2], errPipe[2], status = 0;
    char** args = nbSplitArguments(arguments, &argc);
    char** argv = (char**)calloc((size_t)argc + 2, sizeof(char*));
    char* resolved = nbResolveExe(exe);
    char** envp;
    int envCount = 0, extra = 0;
    char* pathEntry = NULL;
    char* watcomEntries[4] = { NULL, NULL, NULL, NULL };
    pid_t pid;
    FcBuf out = {0}, err = {0};
    if (!argv) fbOutOfMemory();
    argv[0] = (char*)exe;
    for (i = 0; i < argc; i++) argv[i + 1] = args[i];
    while (environ[envCount]) envCount++;
    envp = (char**)calloc((size_t)envCount + 8, sizeof(char*));
    if (!envp) fbOutOfMemory();
    /* a portable toolchain (w64devkit) finds its other programs through the PATH: its folder comes first */
    if (exe[0] == '/' && strrchr(exe, '/') != exe) {
        const char* old = getenv("PATH");
        size_t dl = (size_t)(strrchr(exe, '/') - exe);
        pathEntry = (char*)malloc(dl + strlen(old ? old : "") + 8);
        if (!pathEntry) fbOutOfMemory();
        sprintf(pathEntry, "PATH=%.*s:%s", (int)dl, exe, old ? old : "");
    }
    /* (Open Watcom: WATCOM, INCLUDE, EDPATH) */
    if (exe[0] == '/') {
        char bin[4096], root[4096], probe[4200];
        const char* slash = strrchr(exe, '/');
        snprintf(bin, sizeof bin, "%.*s", (int)(slash - exe), exe);
        slash = strrchr(bin, '/');
        if (slash && slash != bin) {
            snprintf(root, sizeof root, "%.*s", (int)(slash - bin), bin);
            snprintf(probe, sizeof probe, "%s/h/stdio.h", root);
            if (nbFileExists(probe)) {
                char* p0 = (char*)malloc(8300);
                char* p1 = (char*)malloc(8300);
                char* p2 = (char*)malloc(8300);
                if (!p0 || !p1 || !p2) fbOutOfMemory();
                snprintf(p0, 8300, "WATCOM=%s", root);
                snprintf(p1, 8300, "INCLUDE=%s/h:%s/h/win", root, root);
                snprintf(p2, 8300, "EDPATH=%s/eddat", root);
                watcomEntries[0] = p0; watcomEntries[1] = p1; watcomEntries[2] = p2;
                snprintf(probe, sizeof probe, "%s/binw", root);
                if (nbDirExists(probe)) {
                    const char* path = pathEntry ? pathEntry + 5 : getenv("PATH");
                    char* p3 = (char*)malloc(strlen(path ? path : "") + 9000);
                    if (!p3) fbOutOfMemory();
                    if (!path || !strstr(path, probe)) { sprintf(p3, "PATH=%s:%s:%s", bin, probe, path ? path : ""); free(pathEntry); pathEntry = p3; }
                    else free(p3);
                }
            }
        }
    }
    for (i = 0; i < envCount; i++) {
        const char* e = environ[i];
        if (pathEntry && strncmp(e, "PATH=", 5) == 0) continue;
        if (watcomEntries[0] && (strncmp(e, "WATCOM=", 7) == 0 || strncmp(e, "INCLUDE=", 8) == 0 || strncmp(e, "EDPATH=", 7) == 0)) continue;
        envp[extra++] = (char*)e;
    }
    if (pathEntry) envp[extra++] = pathEntry;
    for (i = 0; i < 3; i++) if (watcomEntries[i]) envp[extra++] = watcomEntries[i];
    envp[extra] = NULL;
    fcBufStr(&out, "");
    fcBufStr(&err, "");
    pthread_mutex_lock(&nbForkLock);
    if (!resolved || pipe(outPipe) != 0 || pipe(errPipe) != 0) {
        pthread_mutex_unlock(&nbForkLock);
        fcBufFmt(&out, "Could not run '%s': No such file or directory\n", exe);
        goto done;
    }
    pid = fork();
    if (pid == 0) {
        signal(SIGPIPE, SIG_DFL);   /* (forge ignores SIGPIPE: the child gets the default) */
        dup2(outPipe[1], 1); dup2(errPipe[1], 2);
        close(outPipe[0]); close(outPipe[1]); close(errPipe[0]); close(errPipe[1]);
        if (workDir && chdir(workDir) != 0) _exit(127);
        execve(resolved, argv, envp);
        _exit(127);
    }
    close(outPipe[1]); close(errPipe[1]);
    pthread_mutex_unlock(&nbForkLock);
    if (pid < 0) { close(outPipe[0]); close(errPipe[0]); fcBufFmt(&out, "Could not run '%s': fork failed\n", exe); goto done; }
    {
        struct pollfd fds[2];
        int open = 2;
        char buf[8192];
        fds[0].fd = outPipe[0]; fds[0].events = POLLIN;
        fds[1].fd = errPipe[0]; fds[1].events = POLLIN;
        while (open > 0) {
            int k;
            if (poll(fds, 2, -1) < 0) { if (errno == EINTR) continue; break; }
            for (k = 0; k < 2; k++) {
                ssize_t got;
                if (fds[k].fd < 0 || !(fds[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
                got = read(fds[k].fd, buf, sizeof buf);
                if (got > 0) fcBufPut(k == 0 ? &out : &err, buf, (size_t)got);
                else { close(fds[k].fd); fds[k].fd = -1; open--; }
            }
        }
        {
            struct rusage ru;
            memset(&ru, 0, sizeof ru);
            while (wait4(pid, &status, 0, &ru) < 0 && errno == EINTR) { }
            r.cpuMs = (long long)ru.ru_utime.tv_sec * 1000 + ru.ru_utime.tv_usec / 1000 + (long long)ru.ru_stime.tv_sec * 1000 + ru.ru_stime.tv_usec / 1000;
        }
        r.ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
done:
    r.ms = nbNowMs() - started;
    fcBufPut(&out, err.p, err.len);
    r.text = out.p;
    r.len = out.len;
    fcBufFree(&err);
    for (i = 0; i < argc; i++) free(args[i]);
    free(args);
    free(argv);
    free(envp);
    free(resolved);
    free(pathEntry);
    for (i = 0; i < 3; i++) free(watcomEntries[i]);
    return r;
}
#endif
/* The build runs with a short log: no command lines, of the tools' messages the errors (nbBuild; not verbose, not a dry run) */
static bool nbBrief;
static bool nbLineHas(const char* s, size_t n, const char* what) {
    size_t k = strlen(what), i;
    for (i = 0; i + k <= n; i++) if (memcmp(s + i, what, k) == 0) return true;
    return false;
}
/* A line that goes with the one before: empty, indented (`   inlined from 'f' at ...:`, `      |   ^~~`), or a source line whose number fills its column (`36412 |   if (x)`) */
static bool nbLineGoesOn(const char* s, size_t n) {
    size_t i = 0;
    if (n == 0 || s[0] == ' ' || s[0] == '\t') return true;
    while (i < n && s[i] >= '0' && s[i] <= '9') i++;
    return i > 0 && i + 1 < n && s[i] == ' ' && s[i + 1] == '|';
}
/* The head of the messages after it: where they are (`a.c: In function 'f':`, `In function 'f',` + `inlined from`, `In file included from`) */
static bool nbLineIsHead(const char* s, size_t n) {
    static const char* const at[] = { ": In function ", ": At top level", "In file included from ", ": In Funktion ", ": Auf h\xc3\xb6""chster Ebene" };
    size_t i;
    for (i = 0; i < sizeof at / sizeof at[0]; i++) if (nbLineHas(s, n, at[i])) return true;
    return (n > 12 && memcmp(s, "In function ", 12) == 0) || (n > 12 && memcmp(s, "In Funktion ", 12) == 0);
}
/* What a tool said without the warnings of the generated C: a message goes with the lines that belong to it (the source line, the notes, "In function"). When
 * nothing would be left of a tool that failed, all of it stays. */
static void nbAppendMessages(FcBuf* log, const char* text, size_t len, bool failed) {
    size_t at = 0, before = log->len, headAt = 0, headEnd = 0, lastAt = 0, lastEnd = 0;   /* (last: the head before this one) */
    bool keep = true, inHead = false;   /* the message the line belongs to; the line before was of a head */
    while (at < len) {
        const char* s = text + at;
        const char* e = (const char*)memchr(s, '\n', len - at);
        size_t n = e ? (size_t)(e - s) + 1 : len - at, t = n;
        while (t > 0 && (s[t - 1] == '\n' || s[t - 1] == '\r')) t--;
        if (nbLineGoesOn(s, t)) { if (inHead) headEnd = at + n; else if (keep && t > 0) fcBufPut(log, s, n); }
        else if (nbLineIsHead(s, t)) {
            /* (the head of the messages that follow: written with the first that stays) */
            if (!inHead) { lastAt = headAt; lastEnd = headEnd; headAt = at; }
            headEnd = at + n;
            inHead = true;
        } else {
            /* (after a warning the head stays for the next message of the function; the head of a note that goes with it is the note's alone) */
            bool note = nbLineHas(s, t, ": note:") || nbLineHas(s, t, ": Anmerkung:");
            if (!note) keep = !(nbLineHas(s, t, "warning:") || nbLineHas(s, t, "Warnung:") || nbLineHas(s, t, ": warning C") || nbLineHas(s, t, "warning generated.") || nbLineHas(s, t, "warnings generated.") || nbLineHas(s, t, "(the object from the object cache)"))
                && !(!memchr(s, ' ', t) && t > 2 && (memcmp(s + t - 2, ".c", 2) == 0 || (t > 4 && memcmp(s + t - 4, ".cpp", 4) == 0)));   /* (cl names the file it compiles, clang counts: `2 warnings generated.`) */
            if (note && !keep && inHead) { headAt = lastAt; headEnd = lastEnd; }
            inHead = false;
            if (keep) { if (headEnd) fcBufPut(log, text + headAt, headEnd - headAt); headAt = headEnd = 0; fcBufPut(log, s, n); }
        }
        at += n;
    }
    if (failed && log->len == before) fcBufPut(log, text, len);
}
static void nbAppendRun(FcBuf* log, NbRunResult* r) {
    if (r->text && !nbBrief) fcBufPut(log, r->text, r->len);
    else if (r->text) {
        nbAppendMessages(log, r->text, r->len, !r->ok);
        if (log->len > 0 && log->p[log->len - 1] != '\n') fcBufChar(log, '\n');
    }
    free(r->text);
    r->text = NULL;
}
/* The command line of a tool into the log */
static void nbLogCommand(FcBuf* log, const char* exe, const char* args) { if (!nbBrief) fcBufFmt(log, "%s %s\n", exe, args); }
static NbRunResult nbRunCommand(FcCtx* c, const char* command, const char* workDir) {
    const char* space = strchr(command, ' ');
    return nbRun(space ? fcStrN(c, command, (size_t)(space - command)) : command, space ? space + 1 : "", workDir);
}

/* ---- the command lines (CompilerCommand, BuildCommands, SplitCommands, ArchiveCommand, ToolchainStamp) ---- */
/* The lines of a file (File.ReadLines) that start with prefix, the rest of each */
static FcList* nbLinesWith(FcCtx* c, const char* path, const char* prefix, int maxLines) {
    FcList* l = fcListNew(c);
    size_t n = 0;
    uint8_t* data = fbReadFile(path, &n);
    size_t i = 0, pl = strlen(prefix);
    int lines = 0;
    if (!data) return l;
    while (i < n && (maxLines < 0 || lines < maxLines)) {
        size_t e = i;
        while (e < n && data[e] != '\n') e++;
        if (e - i >= pl && memcmp(data + i, prefix, pl) == 0) {
            size_t end = e;
            if (end > i && data[end - 1] == '\r') end--;
            fcListAdd(c, l, (void*)fcStrN(c, (const char*)data + i + pl, end - i - pl));
        }
        lines++;
        i = e + 1;
    }
    free(data);
    return l;
}
/* TinyCC for Windows (0.9.27) has no winsock2.h, ws2tcpip.h and ws2_32.def: the sockets of the runtime (fire_rt.h, fire_debug.h) and of the net package take
 * them from native/runtime/tcc - its include folder when the tcc has no winsock2.h of its own, its lib folder when the tcc has no ws2_32.def. The lib folder has
 * the names of the DLLs of Windows today (ws2_32, advapi32, shell32, ole32, winmm, crypt32 ...; kernel32, user32 and gdi32 in place of TinyCC's, which are those of
 * Windows XP) and what its msvcrt.def lacks (fire_msvcrt.def). advapi32, shell32, user32 and gdi32 are linked without being asked for, as MinGW and MSVC do. */
static void nbTccWinsock(FcCtx* c, const NbToolchain* t, FcBuf* args, bool compileOnly) {
    const char* program = nbFindC(c, t);
    const char* home = program ? fcDirectoryName(c, program) : NULL;
    const char* own = nbCombine(c, nbCombine(c, nbNativeRoot, "runtime"), "tcc");
    if (!nbFileExists(nbCombine(c, own, "include/winsock2.h"))) return;
    if (!home || (!nbFileExists(nbCombine(c, home, "include/winsock2.h")) && !nbFileExists(nbCombine(c, home, "include/winapi/winsock2.h"))))
        fcBufFmt(args, "-I\"%s\" ", nbCombine(c, own, "include"));
    if (!compileOnly && (!home || !nbFileExists(nbCombine(c, home, "lib/ws2_32.def")))) fcBufFmt(args, "-L\"%s\" -ladvapi32 -lshell32 -luser32 -lgdi32 -lfire_msvcrt ", nbCombine(c, own, "lib"));
}
/* the compiler command line for the generated file (CompilerCommand). language: "c++" or "c". */
static NbCommand* nbCompilerCommand(FcCtx* c, const NbToolchain* t, const FgTarget* target, const char* cppFile, const char* includeDir, const char* exe, bool sharedLibrary,
    FcList* extraIncludeDirs, bool gui, const char* language, bool compileOnly, FcList* extraInputs, const char* programFile, const char* natives, bool sections) {
    const char* kind = nbKind(t);
    bool isC = streq0(language, "c");
    const char* std = isC ? (t->cstd ? t->cstd : "c11") : (t->std ? t->std : "c++17");
    FcList* libs = fcListNew(c);
    const char* linkSource = programFile ? programFile : cppFile;
    bool debugBuild;
    FcList* includes = fcListNew(c);
    FcBuf args = {0};
    const char* exeName;
    int i;
    if (!extraInputs) extraInputs = fcListNew(c);
    if (t->libs) for (i = 0; i < t->libs->count; i++) fcListAdd(c, libs, t->libs->items[i]);
    for (i = 0; i < target->linkLibCount; i++) fcListAdd(c, libs, (void*)target->linkLibs[i]);
    /* the generated program asks for libraries it needs (`// fire-link: dl`, those of the packages): -ldl, dl.lib with msvc */
    if (!compileOnly && nbFileExists(linkSource)) {
        FcList* wanted = nbLinesWith(c, linkSource, "// fire-link: ", -1);
        for (i = 0; i < wanted->count; i++) {
            const char* lib = fgTrim(c, (const char*)wanted->items[i]);
            const char* flag;
            /* msvc: the C library has the maths, and the runtime takes threads and libraries from Win32 - no pthread.lib, dl.lib, m.lib */
            if (streq0(kind, "msvc") && (streq0(lib, "pthread") || streq0(lib, "dl") || streq0(lib, "m"))) continue;
            /* clang on Windows (Visual Studio's LLVM: the ABI of MSVC, lld-link) has no pthread.lib or m.lib either - fire's runtime uses Win32 there */
            if (streq0(kind, "clang") && streq0(target->platform, "windows") && (streq0(lib, "pthread") || streq0(lib, "m"))) continue;
            /* MinGW has no libdl (LoadLibrary is in kernel32) */
            if (streq0(target->platform, "windows") && streq0(lib, "dl")) continue;
            flag = fcStartsWith(lib, "framework:") ? fcFmt(c, "-framework %s", lib + 10) : streq0(kind, "msvc") ? fcFmt(c, "%s.lib", lib) : fcFmt(c, "-l%s", lib);
            if (!fcListHasStr(libs, flag)) fcListAdd(c, libs, (void*)flag);
        }
    }
    /* msvc: cl links only what it is told (an IDE project adds the Win32 libraries itself) - the libraries MinGW's gcc always links, so a package that works
     * with MinGW also links with cl (advapi32: the registry and CryptoAPI of tls and windows, shell32, user32, kernel32) */
    if (!compileOnly && streq0(kind, "msvc")) {
        static const char* const msvcDefaults[] = { "advapi32.lib", "shell32.lib", "user32.lib", "kernel32.lib" };
        for (i = 0; i < (int)(sizeof msvcDefaults / sizeof msvcDefaults[0]); i++) if (!fcListHasStr(libs, msvcDefaults[i])) fcListAdd(c, libs, (void*)msvcDefaults[i]);
    }
    /* a debug build (`#define FIRE_DEBUG 1` at the top of the program): no optimization, debug information, not stripped */
    debugBuild = (!sharedLibrary || streq0(nbFileName(linkSource), "fire_plugin.c")) && nbFileExists(linkSource) && nbLinesWith(c, linkSource, "#define FIRE_DEBUG 1", 60)->count > 0;
    if (t->includeDirs) for (i = 0; i < t->includeDirs->count; i++) fcListAdd(c, includes, t->includeDirs->items[i]);
    if (extraIncludeDirs) for (i = 0; i < extraIncludeDirs->count; i++) fcListAdd(c, includes, extraIncludeDirs->items[i]);
    /* a toolchain with a driver of its own (Open Watcom) builds its command line itself */
    if (nbIsWatcom(kind)) return nbWatcomCommand(c, t, target, cppFile, includeDir, exe, includes, libs, compileOnly, extraInputs, debugBuild);
    if (streq0(kind, "custom")) {
        FcList* ca = fcListNew(c);
        const char* command;
        const char* space;
        if (!t->command) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, "native-config: a custom toolchain needs a command");
        if (t->args) for (i = 0; i < t->args->count; i++) fcListAdd(c, ca, t->args->items[i]);
        for (i = 0; i < target->compileArgCount; i++) fcListAdd(c, ca, (void*)target->compileArgs[i]);
        command = fgReplace(c, t->command, "{cpp}", fcFmt(c, "\"%s\"", cppFile));
        command = fgReplace(c, command, "{c}", fcFmt(c, "\"%s\"", cppFile));
        command = fgReplace(c, command, "{natives}", natives ? fcFmt(c, "\"%s\"", natives) : "");
        command = fgReplace(c, command, "{dir}", fcFmt(c, "\"%s\"", includeDir));
        command = fgReplace(c, command, "{out}", fcFmt(c, "\"%s\"", exe));
        command = fgReplace(c, command, "{args}", fgJoin(c, ca, " "));
        command = fgReplace(c, command, "{libs}", fgJoin(c, libs, " "));
        space = strchr(command, ' ');
        return space ? nbCommand(c, fcStrN(c, command, (size_t)(space - command)), space + 1) : nbCommand(c, command, "");
    }
    fcBufStr(&args, "");
    if (streq0(kind, "msvc")) {
        bool smallMsvc = nbIsSizeProfile(t->optimization);
        bool windowsGui;
        const char* found;
        fcBufFmt(&args, "%s %s ", fcFmt(c, "/std:%s", std), debugBuild ? "/Od /Zi" : smallMsvc ? "/O1 /Gy /Gw" : t->optimization ? t->optimization : "/O2");
        /* /bigobj: a large module (ui, a program split into units) has more sections than the default COFF object allows (C1128) */
        fcBufStr(&args, "/bigobj ");
        if (sharedLibrary) fcBufStr(&args, "/LD ");
        if (compileOnly) fcBufStr(&args, "/c ");
        if (t->args) for (i = 0; i < t->args->count; i++) fcBufFmt(&args, "%s ", (const char*)t->args->items[i]);
        for (i = 0; i < target->compileArgCount; i++) fcBufFmt(&args, "%s ", target->compileArgs[i]);
        /* /Tc marks only the generated file as C: /TC would make cl take every file on its command line for C, also the .obj/.lib inputs and libraries (C1083);
         * the link of a split program has an object file there (cl links it as it is) */
        fcBufFmt(&args, isC && !nbEndsWithI(cppFile, ".obj") && !nbEndsWithI(cppFile, ".o") ? "/Tc\"%s\" " : "\"%s\" ", cppFile);
        for (i = 0; i < extraInputs->count; i++) fcBufFmt(&args, "\"%s\" ", (const char*)extraInputs->items[i]);
        fcBufFmt(&args, "/I\"%s\" ", includeDir);
        for (i = 0; i < includes->count; i++) fcBufFmt(&args, "/I\"%s\" ", (const char*)includes->items[i]);
        if (compileOnly) {
            NbCommand* k;
            fcBufFmt(&args, "/Fo:\"%s\"", exe);
            found = nbFind(c, t);
            k = nbCommand(c, found ? found : nbEffectiveCompiler(t), fcBufDone(c, &args));
            if (isC) { k->source = cppFile; k->output = exe; }
            return k;
        }
        /* (the link of a split program: only objects, nothing that /Fo would name) */
        if (isC && (nbEndsWithI(cppFile, ".obj") || nbEndsWithI(cppFile, ".o"))) fcBufFmt(&args, "/Fe:\"%s\"", exe);
        else fcBufFmt(&args, "/Fe:\"%s\" /Fo:\"%s\"", exe, nbCombine(c, includeDir, isC ? "fire_program.obj" : "fire_natives.obj"));
        windowsGui = gui && !sharedLibrary && streq0(target->name, "windows");
        /* the libraries go to the linker, after /link (cl itself would take them for inputs to compile) */
        if (libs->count > 0 || (smallMsvc && !sharedLibrary) || windowsGui) fcBufStr(&args, " /link");
        for (i = 0; i < libs->count; i++) fcBufFmt(&args, " %s", (const char*)libs->items[i]);
        if (smallMsvc && !sharedLibrary) fcBufStr(&args, " /OPT:REF /OPT:ICF");
        if (windowsGui) fcBufStr(&args, " /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup");   /* no console window; the program still starts at main */
    } else {
        bool tcc = streq0(kind, "tcc");
        bool small = nbIsSizeProfile(t->optimization) && !tcc && !debugBuild;   /* (TinyCC keeps every function anyway: no sections to drop) */
        bool gcLibraries = false;
        bool apple = false;
#ifdef __APPLE__
        apple = true;
#endif
        /* (the size profile of TinyCC is its usual flag: "size" is a name of the profile, not a flag of the compiler) */
        fcBufFmt(&args, "-std=%s %s ", std, debugBuild ? "-O0 -g" : small ? "-Os -ffunction-sections -fdata-sections"
            : t->optimization && !nbIsSizeProfile(t->optimization) ? t->optimization : "-O2");
        /* a library of linkage "static": every function in its own section */
        if (sections && !small && !tcc && !debugBuild && !streq0(kind, "emscripten")) fcBufStr(&args, "-ffunction-sections -fdata-sections ");
        if (!tcc && !debugBuild) for (i = 0; i < extraInputs->count; i++) if (nbEndsWithI((const char*)extraInputs->items[i], ".a")) gcLibraries = true;
        if (compileOnly) fcBufStr(&args, "-c ");
        /* MinGW: the big COFF object, as /bigobj of MSVC (a large module has more sections than a COFF object allows: "too many sections") */
        if ((streq0(kind, "gcc") || streq0(kind, "clang")) && streq0(target->platform, "windows")) fcBufStr(&args, "-Wa,-mbig-obj ");
        /* a library for the VM carries its C++ runtime */
        if (sharedLibrary) fcBufStr(&args, tcc ? "-shared " : apple ? "-dynamiclib -fPIC " : "-shared -fPIC ");
        /* the library of a package has a runtime of its own: it keeps to that one also where the program that loads it exports its symbols (a VM built with
         * TinyCC exports all of them, a program with -rdynamic too) - else the library writes into the tables of the VM */
        if (sharedLibrary && extraIncludeDirs && !apple && !streq0(target->platform, "windows")) fcBufStr(&args, "-Wl,-Bsymbolic ");
        if (t->args) for (i = 0; i < t->args->count; i++) fcBufFmt(&args, "%s ", (const char*)t->args->items[i]);
        for (i = 0; i < target->compileArgCount; i++) fcBufFmt(&args, "%s ", target->compileArgs[i]);
        if (gui && !sharedLibrary && streq0(target->name, "windows")) fcBufStr(&args, tcc ? "-Wl,-subsystem=windows " : "-mwindows ");
        fcBufFmt(&args, "\"%s\" ", cppFile);
        for (i = 0; i < extraInputs->count; i++) fcBufFmt(&args, "\"%s\" ", (const char*)extraInputs->items[i]);
        fcBufFmt(&args, "-I\"%s\" ", includeDir);
        for (i = 0; i < includes->count; i++) fcBufFmt(&args, "-I\"%s\" ", (const char*)includes->items[i]);
        if (tcc && streq0(target->platform, "windows")) nbTccWinsock(c, t, &args, compileOnly);
        fcBufFmt(&args, "-o \"%s\"", exe);
        if (compileOnly && streq0(kind, "emscripten")) for (i = 0; i < libs->count; i++) if (fcStartsWith((const char*)libs->items[i], "-s")) fcBufFmt(&args, " %s", (const char*)libs->items[i]);
        if (compileOnly) {
            const char* found = isC ? nbFindC(c, t) : nbFind(c, t);
            NbCommand* k = nbCommand(c, found ? found : isC ? nbEffectiveCCompiler(c, t) : nbEffectiveCompiler(t), fcBufDone(c, &args));
            if (isC) { k->source = cppFile; k->output = exe; }
            return k;
        }
        /* the C library of the program: libm (clang and TinyCC for Windows have none: it is part of the C runtime there) */
        if (isC && !sharedLibrary && !streq0(kind, "emscripten") && !((streq0(kind, "clang") || tcc) && streq0(target->platform, "windows")) && !fcListHasStr(libs, "-lm")) fcListAdd(c, libs, (void*)"-lm");
        for (i = 0; i < libs->count; i++) fcBufFmt(&args, " %s", (const char*)libs->items[i]);
        /* a program without symbols and debug information is about half the size; "size" lets the linker drop what nothing uses */
        if (!sharedLibrary && !streq0(kind, "emscripten")) {
            if (small || gcLibraries) fcBufStr(&args, apple ? " -Wl,-dead_strip" : " -Wl,--gc-sections");
            if (t->strip != 0 && !debugBuild) fcBufStr(&args, apple ? " -Wl,-x" : " -s");
        }
    }
    if (isC && !streq0(kind, "msvc")) { const char* f = nbFindC(c, t); exeName = f ? f : nbEffectiveCCompiler(c, t); }
    else { const char* f = nbFind(c, t); exeName = f ? f : nbEffectiveCompiler(t); }
    return nbCommand(c, exeName, fcBufDone(c, &args));
}
/* What the natives in C++ of a program come from (the packages and bridges named in the file), for a message. */
static const char* nbNativesInCpp(FcCtx* c, const char* nativesFile) {
    FcList* lines = nbLinesWith(c, nativesFile, "// ---- package ", -1);
    FcList* names = fcListNew(c);
    int i;
    for (i = 0; i < lines->count; i++) {
        const char* l = (const char*)lines->items[i];
        const char* sp = strchr(l, ' ');
        const char* name = sp ? fcStrN(c, l, (size_t)(sp - l)) : l;
        if (!fcListHasStr(names, name)) fcListAdd(c, names, (void*)name);
    }
    return names->count > 0 ? fgJoin(c, names, ", ") : "a bridge of the compiler";
}
/* The commands that build the program: the C file alone, or - with natives in C++ - the C file to an object file, then the C++ file compiled and linked with it. */
static FcList* nbBuildCommands(FcCtx* c, const NbToolchain* t, const FgTarget* target, const char* cFile, const char* nativesFile, const char* workDir, const char* exe, bool gui, FcList* libraries) {
    FcList* r;
    const char* obj;
    FcList* inputs;
    int i;
    if (!nativesFile || streq0(nbKind(t), "custom")) {
        r = nbIsWatcom(nbKind(t)) ? nbWatcomPreCommands(c, t, target, workDir) : fcListNew(c);   /* (Open Watcom: the startup code of a target without an operating system) */
        fcListAdd(c, r, nbCompilerCommand(c, t, target, cFile, workDir, exe, false, NULL, gui, "c", false, libraries, NULL, nativesFile, false));
        return r;
    }
    if (!nbCompilesCpp(t))
        fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "native-config: The program uses natives in C++ (%s): the toolchain '%s' compiles only C. Build it with gcc, clang or msvc (--toolchain).", nbNativesInCpp(c, nativesFile), nbKind(t)));
    obj = nbCombine(c, workDir, streq0(nbKind(t), "msvc") ? "fire_program.obj" : "fire_program.o");
    r = fcListNew(c);
    fcListAdd(c, r, nbCompilerCommand(c, t, target, cFile, workDir, obj, false, NULL, gui, "c", true, NULL, NULL, NULL, false));
    inputs = fcListNew(c);
    fcListAdd(c, inputs, (void*)obj);
    if (libraries) for (i = 0; i < libraries->count; i++) fcListAdd(c, inputs, libraries->items[i]);
    fcListAdd(c, r, nbCompilerCommand(c, t, target, nativesFile, workDir, exe, false, NULL, gui, "c++", false, inputs, cFile, NULL, false));
    return r;
}
/* The memory programs can take now without swapping, in MB; 0: nobody says it here (macOS) */
static long nbFreeMemoryMb(void) {
#if defined(_WIN32)
    MEMORYSTATUSEX m;
    m.dwLength = sizeof m;
    return GlobalMemoryStatusEx(&m) ? (long)(m.ullAvailPhys / (1024 * 1024)) : 0;
#elif defined(__linux__)
    FILE* f = fopen("/proc/meminfo", "r");
    char line[256];
    unsigned long long kb = 0;
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) if (sscanf(line, "MemAvailable: %llu", &kb) == 1) break;
    fclose(f);
    return (long)(kb / 1024);
#else
    return 0;
#endif
}
/* The number of compilers a build runs at the same time: FIRE_BUILD_JOBS, else the cores of the machine, but no more than the free memory has room for:
 * NB_JOB_MEMORY_MB each. Measured with spark (gcc 13): a unit takes 0.2 to 0.5 GB, a module that stays one file up to 2.2 GB (circuits: natives of its own), and
 * forge itself holds 3 GB by then, which are not free. A machine with 5 GB free runs 3. */
#define NB_JOB_MEMORY_MB 1536
static int nbBuildJobs(void) {
    const char* v = getenv("FIRE_BUILD_JOBS");
    long n = v ? strtol(v, NULL, 10) : 0;
    long cores = sysconf(_SC_NPROCESSORS_ONLN), memory;
    if (n > 0) return (int)n;
    memory = nbFreeMemoryMb();
    if (memory > 0 && memory / NB_JOB_MEMORY_MB < cores) cores = memory / NB_JOB_MEMORY_MB;
    return cores > 0 ? (int)cores : 1;
}
typedef struct NbObj { const char* name; const char* obj; } NbObj;
static int nbCmpObj(const void* a, const void* b) {
    const NbObj* x = *(const NbObj* const*)a;
    const NbObj* y = *(const NbObj* const*)b;
    const char* nx = streq0(x->name, "fire_program.c") ? "" : x->name;
    const char* ny = streq0(y->name, "fire_program.c") ? "" : y->name;
    return strcmp(nx, ny);
}
static const char* nbIncludesHash(FcCtx* c, const char* workDir);
static void nbObjectKeyFor(FcCtx* c, const NbToolchain* t, const FgTarget* target, NbCommand* cmd, const char* source, const char* obj, const char* workDir, const char* includes);
/* The command that compiles a unit of a split program (or of a library in units) with msvc: FIRE_SPLIT_OPTIMIZE when it optimises (the header's
 * FIRE_SPLIT_INLINE: cl has no __OPTIMIZE__), and the debug information in the object (/Z7 instead of /Zi: the units compiled side by side would all write
 * the same vc*.pdb - C1041 - and an object with its own is one the object cache can keep). Other kinds: as it is. */
static NbCommand* nbUnitCommand(FcCtx* c, NbCommand* cmd, const char* kind) {
    NbCommand* k;
    const char* zi;
    if (!streq0(kind, "msvc")) return cmd;
    k = (NbCommand*)fcAlloc(c, sizeof *k);
    *k = *cmd;
    if ((zi = strstr(k->args, "/Od /Zi ")) != NULL) k->args = fcFmt(c, "%.*s/Od /Z7 %s", (int)(zi - k->args), k->args, zi + 8);
    else if (!strstr(k->args, "/Od ")) k->args = fcFmt(c, "/DFIRE_SPLIT_OPTIMIZE %s", k->args);
    return k;
}
/* The commands of a split program: each unit to an object file (in the order of units), then the command that links them. */
static FcList* nbSplitCommands(FcCtx* c, const NbToolchain* t, const FgTarget* target, FcList* units, const char* headerName, const char* nativesFile, const char* workDir,
    const char* exe, bool gui, const NbToolchain* nativesToolchain, FcList* extraObjects) {
    const char* header = nbCombine(c, workDir, headerName);
    FcList* commands = fcListNew(c);
    FcList* pairs = fcListNew(c);
    FcList* ordered = fcListNew(c);
    FcList* rest;
    const char* includes = nbIncludesHash(c, workDir);
    int i;
    for (i = 0; i < units->count; i++) {
        FgSplitUnit* u = (FgSplitUnit*)units->items[i];
        NbObj* o = (NbObj*)fcAlloc(c, sizeof *o);
        const NbToolchain* ut = u->kind == SUK_Natives && nativesToolchain ? nativesToolchain : t;
        o->name = u->name;
        o->obj = nbCombine(c, workDir, nbChangeExtension(c, u->name, streq0(nbKind(t), "msvc") ? ".obj" : ".o"));
        fcListAdd(c, pairs, o);
        /* (a quick build: the natives of the packages with the toolchain's optimisation, the program without) */
        fcListAdd(c, commands, nbUnitCommand(c, nbCompilerCommand(c, ut, target, nbCombine(c, workDir, u->name), workDir, o->obj, false, NULL, gui, "c", true, NULL, header, NULL, false), nbKind(ut)));
        nbObjectKeyFor(c, ut, target, (NbCommand*)commands->items[commands->count - 1], nbCombine(c, workDir, u->name), o->obj, workDir, includes);
    }
    /* (the objects in the order of the files, not of the compiles: the same program for the same units) */
    if (pairs->count > 1) qsort(pairs->items, (size_t)pairs->count, sizeof(void*), nbCmpObj);   /* (OrderBy is stable; the names differ) */
    for (i = 0; i < pairs->count; i++) fcListAdd(c, ordered, (void*)((NbObj*)pairs->items[i])->obj);
    if (extraObjects) for (i = 0; i < extraObjects->count; i++) fcListAdd(c, ordered, extraObjects->items[i]);   /* (the units of packages, `native.units`) */
    if (nativesFile) fcListAdd(c, commands, nbCompilerCommand(c, nativesToolchain ? nativesToolchain : t, target, nativesFile, workDir, exe, false, NULL, gui, "c++", false, ordered, header, NULL, false));
    else {
        rest = fcListNew(c);
        for (i = 1; i < ordered->count; i++) fcListAdd(c, rest, ordered->items[i]);
        fcListAdd(c, commands, nbCompilerCommand(c, t, target, (const char*)ordered->items[0], workDir, exe, false, NULL, gui, "c", false, rest, header, NULL, false));
    }
    return commands;
}
/* DateTime.Ticks of the last write of a file (100 ns since 0001-01-01, UTC). (FileInfo of a symbolic link - /usr/bin/gcc -> /etc/alternatives/gcc - has the size and time
 * of the link itself, lstat: the stamps below take them so) */
static long long nbTicks(const struct stat* st) {
#if defined(__APPLE__)
    long long ns = (long long)st->st_mtimespec.tv_nsec;
#elif defined(_WIN32)
    long long ns = 0;   /* (the C runtime of Windows has the seconds) */
#else
    long long ns = (long long)st->st_mtim.tv_nsec;
#endif
    return ((long long)st->st_mtime + 62135596800LL) * 10000000LL + ns / 100;
}
/* What identifies the compiler of a toolchain for the caches: its kind, the program (path, size, time), the C standard, optimization and arguments. */
static const char* nbToolchainStamp(FcCtx* c, const NbToolchain* t) {
    const char* found = nbFindC(c, t);
    const char* compiler = found ? found : nbEffectiveCCompiler(c, t);
    const char* file = "";
    struct stat st;
    if (nbFileExists(compiler) && lstat(compiler, &st) == 0) file = fcFmt(c, "%lld@%lld", (long long)st.st_size, nbTicks(&st));
    /* (msvc "yl": its objects and libraries since /Yl- - before, the units of /Yu referred to the object of /Yc, which no program links: LNK2011) */
    return fcFmt(c, "sections|%s%s|%s|%s|%s|%s|%s|%s", nbKind(t), streq0(nbKind(t), "msvc") ? " yl" : "", compiler, file, t->cstd ? t->cstd : "", t->optimization ? t->optimization : "",
        t->args ? fgJoin(c, t->args, " ") : "", t->includeDirs ? fgJoin(c, t->includeDirs, " ") : "");
}
/* ---- the processor a toolchain builds for: x64, x86, arm64, arm ... ---- */
static const char* nbHostArch(void) {
#if defined(__x86_64__) || defined(_M_X64)
    return "x64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#elif defined(__arm__) || defined(_M_ARM)
    return "arm";
#else
    return "other";
#endif
}
/* the first part of a triple (x86_64-w64-mingw32) as such a name */
static const char* nbArchOfTriple(FcCtx* c, const char* triple) {
    size_t n = 0;
    const char* t = triple;
    const char* cpu;
    while (isalnum((unsigned char)t[n]) || t[n] == '_') n++;
    cpu = fcStrN(c, t, n);
    if (!n) return nbHostArch();
    if (streq0(cpu, "x86_64") || streq0(cpu, "amd64")) return "x64";
    if (streq0(cpu, "aarch64") || streq0(cpu, "arm64")) return "arm64";
    if (n == 4 && cpu[0] == 'i' && cpu[2] == '8' && cpu[3] == '6') return "x86";
    if (streq0(cpu, "x86")) return "x86";
    if (fcStartsWith(cpu, "arm")) return "arm";
    return cpu;
}
/* gcc, clang and tcc say it (`-dumpmachine`), cl is in the folder of it, Watcom builds for x86; without a compiler, or one that does not say it: this machine */
static const char* nbToolchainArch(FcCtx* c, const NbToolchain* t) {
    static char asked[4096], answer[32];   /* (once for the same compiler) */
    const char* kind = nbKind(t);
    const char* found;
    const char* line;
    NbRunResult run;
    int i;
    if (nbIsWatcom(kind)) return "x86";
    if (!(streq0(kind, "gcc") || streq0(kind, "clang") || streq0(kind, "tcc") || streq0(kind, "msvc")) || !(found = nbFindC(c, t))) return nbHostArch();
    if (streq0(kind, "msvc")) return nbArchOfTriple(c, nbFileName(nbDirName(c, found)));
    for (i = 0; t->args && i < t->args->count; i++) {
        const char* a = (const char*)t->args->items[i];
        if (streq0(a, "-m32")) return "x86";
        if (streq0(a, "-m64")) return "x64";
        if (fcStartsWith(a, "--target=") || fcStartsWith(a, "-target=")) return nbArchOfTriple(c, strchr(a, '=') + 1);
        if ((streq0(a, "-target") || streq0(a, "-arch")) && i + 1 < t->args->count) return nbArchOfTriple(c, (const char*)t->args->items[i + 1]);
    }
    if (strlen(found) < sizeof asked && streq0(asked, found)) return fcStr(c, answer);
    run = nbRunCore(found, "-dumpmachine", ".");
    line = run.ok && run.text ? fgTrim(c, run.text) : "";
    free(run.text);
    line = strchr(line, '-') ? nbArchOfTriple(c, line) : nbHostArch();
    if (strlen(found) < sizeof asked && strlen(line) < sizeof answer) { strcpy(asked, found); strcpy(answer, line); }
    return line;
}

/* The command that puts an object file into a static library: `ar rcs` next to the compiler, `tcc -ar`, `lib` of msvc. */
static NbCommand* nbArchiveCommand(FcCtx* c, const NbToolchain* t, const char* library, const char* obj) {
    const char* found = nbFindC(c, t);
    const char* compiler = found ? found : nbEffectiveCCompiler(c, t);
    const char* dir;
    const char* name;
    const char* stem;
    const char* exe;
    FcList* candidates = fcListNew(c);
    const char* args = fcFmt(c, "rcs \"%s\" \"%s\"", library, obj);
    int i;
    if (streq0(nbKind(t), "tcc")) return nbCommand(c, compiler, fcFmt(c, "-ar rcs \"%s\" \"%s\"", library, obj));
    if (streq0(nbKind(t), "msvc")) return nbCommand(c, nbCombine(c, nbDirName(c, compiler), "lib.exe"), fcFmt(c, "/nologo /OUT:\"%s\" \"%s\"", library, obj));
    dir = nbDirName(c, compiler);
    name = nbFileName(compiler);
    exe = nbEndsWithI(name, ".exe") ? ".exe" : "";
    stem = nbChangeExtension(c, name, "");
    {
        /* ^(.*?)(gcc|cc|clang|emcc)(-[0-9.]+)?$ */
        size_t n = strlen(stem), vs = n;
        const char* tool = NULL;
        size_t prefixLen = 0;
        static const char* const tools[] = { "gcc", "cc", "clang", "emcc" };
        size_t start;
        while (vs > 0 && (isdigit((unsigned char)stem[vs - 1]) || stem[vs - 1] == '.')) vs--;
        if (vs > 0 && vs < n && stem[vs - 1] == '-') vs--; else vs = n;
        /* the lazy prefix: the first position from which a tool and the version end the name */
        for (start = 0; start <= n && !tool; start++) {
            size_t ends[2] = { n, vs };
            int e, k;
            for (e = 0; e < 2 && !tool; e++)
                for (k = 0; k < 4; k++) {
                    size_t tl = strlen(tools[k]);
                    if (start + tl == ends[e] && strncmp(stem + start, tools[k], tl) == 0) { tool = tools[k]; prefixLen = start; vs = ends[e]; break; }
                }
        }
        if (tool) {
            const char* prefix = fcStrN(c, stem, prefixLen);
            const char* version = fcStr(c, stem + vs);
            if (streq0(tool, "emcc")) fcListAdd(c, candidates, (void*)"emar");
            if (streq0(tool, "clang")) fcListAdd(c, candidates, (void*)fcFmt(c, "%sllvm-ar%s", prefix, version));
            fcListAdd(c, candidates, (void*)fcFmt(c, "%sar", prefix));
            fcListAdd(c, candidates, (void*)fcFmt(c, "%sgcc-ar", prefix));
        }
    }
    fcListAdd(c, candidates, (void*)"ar");
    for (i = 0; i < candidates->count; i++) {
        const char* cand = (const char*)candidates->items[i];
        const char* beside = *dir ? nbCombine(c, dir, fcFmt(c, "%s%s", cand, exe)) : NULL;
        const char* onPath;
        if (beside && nbFileExists(beside)) return nbCommand(c, beside, args);
        if ((onPath = nbFindProgram(c, cand)) != NULL) return nbCommand(c, onPath, args);
    }
    return nbCommand(c, "ar", args);
}

/* ---- the C++ fallback of a C-only compiler ---- */
static NbToolchain* nbCppFallback(FcCtx* c, const NbToolchain* t) {
    NbMachine m;
    const char* k = nbKind(t);
    if (nbCompilesCpp(t) || !t->machineChoice || streq0(k, "files") || streq0(k, "custom")) return NULL;
    m = nbMachineLoad(c, NULL);
    return nbMachineCppFallback(c, &m);
}
/* The line of the build log about it: "TinyCC compiles only C and the program has natives in C++ (gui): built with gcc instead." */
static const char* nbCppFallbackNote(FcCtx* c, const NbToolchain* from, const NbToolchain* to, const char* natives) {
    FcList* names = fcListNew(c);
    FcList* lines = fgSplit(c, natives, '\n');
    int i;
    for (i = 0; i < lines->count; i++) {
        const char* l = (const char*)lines->items[i];
        const char* rest;
        const char* sp;
        const char* name;
        if (!fcStartsWith(l, "// ---- package ")) continue;
        rest = l + 16;
        sp = strchr(rest, ' ');
        name = fgTrim(c, sp ? fcStrN(c, rest, (size_t)(sp - rest)) : rest);
        if (*name && !fcListHasStr(names, name)) fcListAdd(c, names, (void*)name);
    }
    return fcFmt(c, "%s compiles only C and the program has natives in C++ (%s): built with %s instead.", streq0(nbKind(from), "tcc") ? "TinyCC" : nbKind(from),
        names->count > 0 ? fgJoin(c, names, ", ") : "a bridge of the compiler", nbKind(to));
}

/* ---- the cache of whole programs ---- */
#define NB_KEPT_PROGRAMS 8
static const char* nbNativeCacheRoot(FcCtx* c) {
    const char* env = getenv("FIRE_NATIVE_CACHE");
    const char* data = getenv("XDG_DATA_HOME");
    const char* home = getenv("HOME");
    if (env && *env) return env;
#ifdef _WIN32
    /* (LocalApplicationData of Windows: %LOCALAPPDATA% - HOME is usually not set there, which made it \.local\share of the current drive) */
    {
        const char* local = getenv("LOCALAPPDATA");
        if (local && *local) return fcFmt(c, "%s/fire/cache/native", local);
    }
#endif
#ifdef __APPLE__
    return fcFmt(c, "%s/Library/Application Support/fire/cache/native", home ? home : "");
#else
    /* (Environment.SpecialFolder.LocalApplicationData: $XDG_DATA_HOME, else ~/.local/share) */
    if (data && data[0] == '/') return fcFmt(c, "%s/fire/cache/native", data);
    return fcFmt(c, "%s/.local/share/fire/cache/native", home ? home : "");
#endif
}
static void nbHashText(FcSha256* h, const char* text, size_t n) {
    uint8_t len[4];
    len[0] = (uint8_t)n; len[1] = (uint8_t)(n >> 8); len[2] = (uint8_t)(n >> 16); len[3] = (uint8_t)(n >> 24);
    fcShaUpdate(h, len, 4);
    fcShaUpdate(h, (const uint8_t*)text, n);
}
static void nbHashStr(FcCtx* c, FcSha256* h, const char* fc8) {
    (void)c;
    FcBuf u = {0};
    fcBufStr(&u, "");
    fcOut8(&u, fc8);
    nbHashText(h, u.p, u.len);
    fcBufFree(&u);
}
/* The objects of a project: obj/<arch>/<type>/ holds those of its last build of this type (release, performance, quick, debug ...), so that going back to it does
 * not compile again even when the cache of the user has dropped them. They are links to the files of the cache where the file system can do that. What a
 * build does not use any more, it removes from its folder (nbObjectsPrune): one state per type, no history. */
static const char* nbObjectsFolder;       /* (the running build's, NULL: none) */
static const char* nbObjectsDebugRoot;    /* (its folder of a debug build that is always the same one, NULL: none) */
static FcDict* nbObjectsUsed;             /* (the names this build uses) */
static int nbObjectsLock = -1;
static bool nbCopyRaw(const char* from, const char* to);
static void nbObjectsUse(FcCtx* c, const char* name) { if (nbObjectsUsed) fcSetAdd(nbObjectsUsed, fcStr(c, name)); }
/* a file of the cache of the user in the folder of the project: linked, else copied (from the workers too: no context) */
static void nbObjectsKeep(const char* cached, const char* kept) {
    char temp[4200];
    struct stat st;
    if (nbFileExists(kept)) return;
#ifdef _WIN32
    if (fwHardLink(cached, kept)) return;
#else
    if (link(cached, kept) == 0) return;
#endif
    snprintf(temp, sizeof temp, "%s.%lu.tmp", kept, (unsigned long)getpid());
    if (!nbCopyRaw(cached, temp)) return;
    if (stat(cached, &st) == 0) chmod(temp, st.st_mode & 07777);
    if (rename(temp, kept) != 0) remove(temp);
}
static void nbObjectsPrune(FcCtx* c) {
    DIR* d;
    struct dirent* e;
    FcList* old = fcListNew(c);
    int i;
    if (!nbObjectsFolder || !nbObjectsUsed || nbObjectsUsed->used == 0 || !(d = opendir(nbObjectsFolder))) return;
    while ((e = readdir(d)) != NULL) {
        const char* n = e->d_name;
        if (!(nbEndsWithI(n, ".o") || nbEndsWithI(n, ".obj") || nbEndsWithI(n, ".program") || nbEndsWithI(n, ".tmp"))) continue;
        if (!fcDictHas(nbObjectsUsed, n)) fcListAdd(c, old, (void*)nbCombine(c, nbObjectsFolder, n));
    }
    closedir(d);
    for (i = 0; i < old->count; i++) remove((const char*)old->items[i]);
}
static void nbObjectsEnd(void) {
    nbObjectsFolder = NULL; nbObjectsDebugRoot = NULL; nbObjectsUsed = NULL;
    if (nbObjectsLock >= 0) { flock(nbObjectsLock, LOCK_UN); close(nbObjectsLock); nbObjectsLock = -1; }
}
/* the folders of the build `b`; the folder of a debug build only when no other build is in it */
static void nbObjectsBegin(FcCtx* c, const char* objects, const char* debugDir) {
    nbObjectsEnd();
    if (!objects || !nbMkdirs(c, objects)) return;
    nbObjectsFolder = objects;
    nbObjectsUsed = fcDictNew(c, FC_KEY_STR);
    if (debugDir) {
        nbObjectsLock = open(nbCombine(c, objects, ".lock"), O_RDWR | O_CREAT, 0666);
        if (nbObjectsLock < 0) return;
        if (flock(nbObjectsLock, LOCK_EX | LOCK_NB) != 0) { close(nbObjectsLock); nbObjectsLock = -1; return; }
        nbObjectsDebugRoot = debugDir;
    }
}
/* A compiler as the key sees it: its path, size and time. */
static const char* nbProgramStamp(FcCtx* c, const char* executable) {
    const char* found = nbFindProgram(c, executable);
    const char* path = found ? found : executable;
    struct stat st;
    if (nbFileExists(path) && lstat(path, &st) == 0) return fcFmt(c, "%s|%lld|%lld", path, (long long)st.st_size, nbTicks(&st));
    return path;
}
static bool nbIsDebugProgram(const uint8_t* data, size_t n) {
    size_t m = n < 8192 ? n : 8192;
    size_t i;
    const char* d = "#define FIRE_DEBUG 1";
    size_t dl = strlen(d);
    if (m >= dl && memcmp(data, d, dl) == 0) return true;
    for (i = 0; i + dl + 1 <= m; i++) if (data[i] == '\n' && memcmp(data + i + 1, d, dl) == 0) return true;
    return false;
}
/* The key of the build (NULL: it is not cached). quick: the level of a quick build, -1: a normal one. */
static const char* nbProgramCacheKey(FcCtx* c, const NbToolchain* t, const FgTarget* target, const char* workDir, const char* exe, FcList* commands, bool stats, int units, int quick) {
    const char* env = getenv("FIRE_PROGRAM_CACHE");
    const char* k = nbKind(t);
    FcSha256 h;
    const char* root;
    FcList* files;
    bool debug = false;
    int i;
    if ((env && streq0(env, "0")) || stats || !(streq0(k, "gcc") || streq0(k, "clang") || streq0(k, "tcc"))) return NULL;
    fcShaInit(&h);
    root = fcFullPath(c, ".", workDir);
    nbHashStr(c, &h, "fire program cache 1");
    nbHashStr(c, &h, target->name);
    nbHashStr(c, &h, nbToolchainStamp(c, t));
    if (units > 0) nbHashStr(c, &h, fcFmt(c, "split %d", units));
    if (quick >= 0) nbHashStr(c, &h, fcFmt(c, "quick %d", quick));
    for (i = 0; i < commands->count; i++) {
        NbCommand* cmd = (NbCommand*)commands->items[i];
        nbHashStr(c, &h, nbProgramStamp(c, cmd->exe));
        nbHashStr(c, &h, fgReplace(c, fgReplace(c, cmd->args, exe, "<program>"), root, "<build>"));
    }
    files = nbSortedFiles(c, root, true);
    for (i = 0; i < files->count; i++) {
        const char* name = (const char*)files->items[i];
        size_t n = 0;
        uint8_t* data = fbReadFile(nbCombine(c, root, name), &n);
        uint8_t len[8];
        int b;
        if (!data) { if (n == 0 && nbFileExists(nbCombine(c, root, name))) data = (uint8_t*)calloc(1, 1); else return NULL; }
        nbHashStr(c, &h, name);
        for (b = 0; b < 8; b++) len[b] = (uint8_t)((uint64_t)n >> (8 * b));
        fcShaUpdate(&h, len, 8);
        fcShaUpdate(&h, data, n);
        if ((streq0(name, "fire_program.c") || streq0(name, "fire_program.h")) && nbIsDebugProgram(data, n)) debug = true;
        free(data);
    }
    /* (a debug build: its debug information names the files where they were compiled) */
    if (debug) nbHashStr(c, &h, root);
    return fcShaHex(c, &h);
}
static const char* nbProgramCacheFolder(FcCtx* c, const FgTarget* target) { return nbCombine(c, nbCombine(c, nbNativeCacheRoot(c), target->name), "programs"); }
static char nbHexDigit(int v) { return "0123456789abcdef"[v & 15]; }
static const char* nbGuid(FcCtx* c) {
    char b[33];
    int i;
    unsigned char r[16];
#ifdef _WIN32
    {
        /* (no /dev/urandom: the SHA-256 of the time, the counter of the performance, the process, the thread and a number of this process) */
        static volatile LONG serial;
        LARGE_INTEGER qpc;
        long long now = fwNowTicks();
        DWORD ids[2];
        LONG k = InterlockedIncrement(&serial);
        FcSha256 h;
        QueryPerformanceCounter(&qpc);
        ids[0] = GetCurrentProcessId(); ids[1] = GetCurrentThreadId();
        fcShaInit(&h);
        fcShaUpdate(&h, (const uint8_t*)&now, sizeof now); fcShaUpdate(&h, (const uint8_t*)&qpc, sizeof qpc);
        fcShaUpdate(&h, (const uint8_t*)ids, sizeof ids); fcShaUpdate(&h, (const uint8_t*)&k, sizeof k);
        (void)r; (void)i; (void)b;
        return fcStrN(c, fcShaHex(c, &h), 32);
    }
#else
    FILE* f = fopen("/dev/urandom", "rb");
    if (!f || fread(r, 1, 16, f) != 16) { for (i = 0; i < 16; i++) r[i] = (unsigned char)(rand() ^ (int)getpid()); }
    if (f) fclose(f);
#endif
    for (i = 0; i < 16; i++) { b[i * 2] = nbHexDigit(r[i] >> 4); b[i * 2 + 1] = nbHexDigit(r[i]); }
    b[32] = 0;
    return fcStr(c, b);
}
/* The program of this key, copied to exe; false when the cache does not have it. */
static bool nbProgramCacheTryRestore(FcCtx* c, const FgTarget* target, const char* key, const char* exe) {
    const char* dir = nbCombine(c, nbProgramCacheFolder(c, target), key);
    const char* cached = nbCombine(c, dir, "program");
    const char* temp;
    const char* kept = nbObjectsFolder ? nbCombine(c, nbObjectsFolder, fcFmt(c, "%s.program", key)) : NULL;
    struct stat st;
    if (kept) nbObjectsUse(c, nbFileName(kept));
    if (!nbFileExists(cached)) {
        if (!kept || !nbFileExists(kept)) return false;
        dir = NULL;
        cached = kept;
    } else if (kept) nbObjectsKeep(cached, kept);
    temp = fcFmt(c, "%s.%s.tmp", exe, nbGuid(c));
    if (!nbCopyFile(c, cached, temp)) return false;
    if (rename(temp, exe) != 0) { remove(temp); return false; }
    if (stat(cached, &st) == 0) chmod(exe, st.st_mode & 07777);
    if (dir) utimes(dir, NULL);   /* (the newest stay) */
    return true;
}
typedef struct NbAged { const char* path; long long t; } NbAged;
static int nbCmpAgedDesc(const void* a, const void* b) {
    const NbAged* x = *(const NbAged* const*)a;
    const NbAged* y = *(const NbAged* const*)b;
    return x->t > y->t ? -1 : x->t < y->t;
}
static void nbDeleteTree(FcCtx* c, const char* path) {
    DIR* d;
    struct dirent* e;
#ifndef _WIN32
    {   /* (the path itself a link: the link goes, what it points to stays - a store of links, tests/ide/markup-package-classes) */
        struct stat ps;
        if (lstat(path, &ps) == 0 && S_ISLNK(ps.st_mode)) { remove(path); return; }
    }
#endif
    d = opendir(path);
    if (d) {
        while ((e = readdir(d)) != NULL) {
            const char* full;
            if (streq0(e->d_name, ".") || streq0(e->d_name, "..")) continue;
            full = nbCombine(c, path, e->d_name);
#ifndef _WIN32
            {   /* (a link is removed, not followed: what it points to stays) */
                struct stat ls;
                if (lstat(full, &ls) == 0 && S_ISLNK(ls.st_mode)) { remove(full); continue; }
            }
#endif
            if (nbDirExists(full)) nbDeleteTree(c, full); else remove(full);
        }
        closedir(d);
    }
    rmdir(path);
}
/* Puts the program that was just built into the cache, and leaves only the newest programs there. */
static void nbProgramCacheStore(FcCtx* c, const FgTarget* target, const char* key, const char* exe) {
    const char* folder = nbProgramCacheFolder(c, target);
    const char* dir = nbCombine(c, folder, key);
    const char* temp = nbCombine(c, dir, fcFmt(c, "%s.tmp", nbGuid(c)));
    struct stat st;
    FcList* aged = fcListNew(c);
    DIR* d;
    struct dirent* e;
    int i;
    nbMkdirs(c, dir);
    if (!nbCopyFile(c, exe, temp)) return;
    if (stat(exe, &st) == 0) chmod(temp, st.st_mode & 07777);
    if (rename(temp, nbCombine(c, dir, "program")) != 0) { remove(temp); return; }
    if (nbObjectsFolder) nbObjectsKeep(nbCombine(c, dir, "program"), nbCombine(c, nbObjectsFolder, fcFmt(c, "%s.program", key)));
    if ((d = opendir(folder)) == NULL) return;
    while ((e = readdir(d)) != NULL) {
        const char* full;
        if (streq0(e->d_name, ".") || streq0(e->d_name, "..")) continue;
        full = nbCombine(c, folder, e->d_name);
        if (nbDirExists(full) && stat(full, &st) == 0) { NbAged* a = (NbAged*)fcAlloc(c, sizeof *a); a->path = full; a->t = nbTicks(&st); fcListAdd(c, aged, a); }
    }
    closedir(d);
    if (aged->count > 1) qsort(aged->items, (size_t)aged->count, sizeof(void*), nbCmpAgedDesc);
    for (i = NB_KEPT_PROGRAMS; i < aged->count; i++) nbDeleteTree(c, ((NbAged*)aged->items[i])->path);
}

/* ---- the object cache (docs/spec/NATIVE_SPLIT.md, phase 2): the object of each unit of a split program and of a library in units, by its content ----
 * The key is the SHA-256 over the text of the unit, the header next to it (fire_program.h), what every unit of the build folder includes (the runtime, the
 * platform, the headers of the packages: nbIncludesHash), the command (the folders neutral) and the compiler (ToolchainStamp, ProgramStamp). A unit whose key
 * is in `objects/` of the native cache is not compiled: its object is copied. Not for a debug build (its debug information names the folders of the build).
 * FIRE_PROGRAM_CACHE=0 turns it off with the cache of the programs; FIRE_OBJECT_CACHE_MB the size it keeps (default 2048, the oldest go first). */
static bool nbObjectCacheOn(void) { const char* e = getenv("FIRE_PROGRAM_CACHE"); return !(e && streq0(e, "0")); }
static const char* nbObjectCacheFolder(FcCtx* c, const FgTarget* target) { return nbCombine(c, nbCombine(c, nbNativeCacheRoot(c), target->name), "objects"); }
static bool nbObjectSource(const char* name) {
    return nbEndsWithI(name, ".c") || nbEndsWithI(name, ".cpp") || nbEndsWithI(name, ".o") || nbEndsWithI(name, ".obj") || nbEndsWithI(name, ".rsp") || nbEndsWithI(name, ".res")
        || streq0(name, "fire_program.h") || fcStartsWith(name, "fire_project");   /* (.res, fire_project.rc and its icon: the Win32 resources of the program - nbResourcesFor) */
}
/* The hash of what the units of a build folder include: every file in it but the sources (.c, .cpp), the objects and the header of the program. */
static const char* nbIncludesHash(FcCtx* c, const char* workDir) {
    FcList* files;
    FcSha256 h;
    int i;
    if (!nbObjectCacheOn()) return NULL;
    files = nbSortedFiles(c, workDir, true);
    fcShaInit(&h);
    for (i = 0; i < files->count; i++) {
        const char* name = (const char*)files->items[i];
        size_t n = 0;
        uint8_t* data;
        if (nbObjectSource(fcBaseName(name))) continue;
        data = fbReadFile(nbCombine(c, workDir, name), &n);
        nbHashStr(c, &h, name);
        nbHashText(&h, data ? (const char*)data : "", data ? n : 0);
        free(data);
    }
    return fcShaHex(c, &h);
}
/* The key of the command that compiles `source` to `obj` (cmd->objKey: the file in the cache, cmd->obj); none when the cache is off or it is a debug build. */
static void nbObjectKeyFor(FcCtx* c, const NbToolchain* t, const FgTarget* target, NbCommand* cmd, const char* source, const char* obj, const char* workDir, const char* includes) {
    FcSha256 h;
    size_t n = 0, hn = 0;
    uint8_t* text;
    uint8_t* header;
    const char* dir = nbDirName(c, source);
    const char* root = fcFullPath(c, ".", workDir);
    const char* args = cmd->args;
    const char* key;
    const char* name;
    bool debug;
    if (!includes || !nbObjectCacheOn() || streq0(nbKind(t), "custom") || nbIsWatcom(nbKind(t))) return;
    if (!(text = fbReadFile(source, &n))) return;
    header = fbReadFile(nbCombine(c, dir, "fire_program.h"), &hn);
    debug = nbIsDebugProgram(text, n) || (header && nbIsDebugProgram(header, hn));
    if (debug && !(nbObjectsDebugRoot && streq0(nbObjectsDebugRoot, workDir))) { free(text); free(header); return; }
    fcShaInit(&h);
    nbHashStr(c, &h, "fire object cache 1");
    nbHashStr(c, &h, target->name);
    nbHashStr(c, &h, nbToolchainStamp(c, t));
    nbHashStr(c, &h, nbProgramStamp(c, cmd->exe));
    /* (the command with the folders neutral: the unit's own - a library's in the cache - and the build's) */
    args = fgReplace(c, args, dir, "<src>");
    args = fgReplace(c, fgReplace(c, args, root, "<build>"), workDir, "<build>");
    nbHashStr(c, &h, args);
    nbHashStr(c, &h, fcBaseName(source));
    nbHashText(&h, (const char*)text, n);
    nbHashText(&h, header ? (const char*)header : "", header ? hn : 0);
    nbHashStr(c, &h, includes);
    if (debug) nbHashStr(c, &h, root);   /* (its debug information names the folder) */
    free(text);
    free(header);
    key = fcShaHex(c, &h);
    name = fcFmt(c, "%s%s", key, nbEndsWithI(obj, ".obj") ? ".obj" : ".o");
    cmd->objKey = nbCombine(c, nbCombine(c, nbObjectCacheFolder(c, target), fcStrN(c, key, 2)), name);
    if (nbObjectsFolder) { cmd->objKept = nbCombine(c, nbObjectsFolder, name); nbObjectsUse(c, name); }
    cmd->obj = obj;
    nbMkdirs(c, nbDirName(c, cmd->objKey));
}
/* (a copy of a file without the context: the workers of the compilers run it) */
static bool nbCopyRaw(const char* from, const char* to) {
    size_t n = 0;
    uint8_t* data = fbReadFile(from, &n);
    FILE* f;
    bool ok;
    if (!data) return false;
    if (!(f = fopen(to, "wb"))) { free(data); return false; }
    ok = fwrite(data, 1, n, f) == n;
    if (fclose(f) != 0) ok = false;
    free(data);
    if (!ok) remove(to);
    return ok;
}
/* ---- FIRE_OBJECT_STORE=<folder>: what a compiler made, for builds that have a native cache each (the suites of `forge conformance`, docs/tools/testing.md) ----
 * Below the caches: a build goes on as without it - what it says it compiles, it has compiled -, only the compiler itself is not run again for a source it has
 * compiled with the same flags, whoever asked. gcc and clang, a command that makes an object or a shared library out of one source and no other object or library of a folder of its own. The key is
 * the SHA-256 over the preprocessed source (so every header counts, those of the system too), the flags without the paths and the compiler (path, size, time).
 * With debug information nothing is kept (it names the folders of the build). A file is complete when it has its name (rename): several processes can share a folder. */
#ifdef _WIN32
static NbRunResult nbRunStored(const char* exe, const char* arguments, const char* workDir) { return nbRunCore(exe, arguments, workDir); }
#else
/* The place in the store of what this command makes (malloc'd) and *out, its output (malloc'd); NULL: not a command for the store. */
static char* nbStorePlace(const char* store, const char* exe, const char* arguments, const char* workDir, char** out) {
    const char* base = strrchr(exe, '/') ? strrchr(exe, '/') + 1 : exe;
    int argc = 0, i, k, sources = 0;
    char** args;
    char* compiler;
    char* place = NULL;
    bool makes = false, fits = true;
    FcSha256 h;
    struct stat st;
    *out = NULL;
    if (!strstr(base, "gcc") && !strstr(base, "clang") && !streq0(base, "cc")) return NULL;
    args = nbSplitArguments(arguments, &argc);
    fcShaInit(&h);
    nbHashText(&h, "fire object store 1", 19);
    for (i = 0; i < argc; i++) {
        const char* a = args[i];
        size_t n = strlen(a);
        if (streq0(a, "-o") && i + 1 < argc) { free(*out); *out = strdup(args[++i]); continue; }
        if (streq0(a, "-include") && i + 1 < argc) { i++; continue; }
        if (strncmp(a, "-I", 2) == 0) { if (!a[2]) i++; continue; }
        if (streq0(a, "-c") || streq0(a, "-shared")) makes = true;
        else if (a[0] != '-') { if (n > 2 && streq0(a + n - 2, ".c")) { sources++; continue; } fits = false; }
        else if ((a[1] == 'g' && strncmp(a, "-gno", 4) != 0) || strstr(a, "-Map") || strncmp(a, "-M", 2) == 0 || streq0(a, "-E") || streq0(a, "-S") || streq0(a, "-x")
            || streq0(a, "-include-pch") || streq0(a, "--coverage") || strncmp(a, "-fprofile", 9) == 0 || strncmp(a, "-L", 2) == 0 || strstr(a, "-script") || strncmp(a, "-save-temps", 11) == 0) fits = false;
        nbHashText(&h, a, n);
    }
    compiler = fits && makes && sources == 1 && *out ? nbResolveExe(exe) : NULL;
    if (compiler && stat(compiler, &st) == 0) {
        size_t n = 0, need = strlen(arguments) + strlen(*out) + 32;
        char* text = (char*)malloc(strlen(*out) + 16);
        char* pre = (char*)malloc(need);
        char* quoted = (char*)malloc(strlen(*out) + 3);
        const char* at;
        char stamp[96];
        uint8_t* data = NULL;
        if (!text || !pre || !quoted) fbOutOfMemory();
        sprintf(text, "%s.store.i", *out);
        sprintf(quoted, "\"%s\"", *out);
        /* (the same command with -E, its output beside the real one) */
        if ((at = strstr(arguments, quoted)) != NULL) {
            NbRunResult r;
            snprintf(pre, need, "%.*s\"%s\"%s -E -P", (int)(at - arguments), arguments, text, at + strlen(quoted));
            r = nbRunCore(exe, pre, workDir);
            if (r.ok) data = fbReadFile(text, &n);
            free(r.text);
        }
        remove(text);
        /* (a file the assembler takes in - `.incbin`, build/embedres.c - is not in the source: nothing for the store) */
        if (data) {
            size_t m;
            for (m = 0; m + 7 <= n; m++) if (data[m] == '.' && memcmp(data + m, ".incbin", 7) == 0) { free(data); data = NULL; break; }
        }
        if (data) {
            uint8_t digest[32];
            nbHashText(&h, (const char*)data, n);
            nbHashText(&h, compiler, strlen(compiler));
            snprintf(stamp, sizeof stamp, "%lld|%lld", (long long)st.st_size, nbTicks(&st));
            nbHashText(&h, stamp, strlen(stamp));
            fcShaDigest(&h, digest);
            place = (char*)malloc(strlen(store) + 72);
            if (!place) fbOutOfMemory();
            k = sprintf(place, "%s/", store);
            for (i = 0; i < 32; i++) k += sprintf(place + k, i == 1 ? "/%02x" : "%02x", digest[i]);
            free(data);
        }
        free(text); free(pre); free(quoted);
    }
    free(compiler);
    for (i = 0; i < argc; i++) free(args[i]);
    free(args);
    if (!place) { free(*out); *out = NULL; }
    return place;
}
static NbRunResult nbRunStored(const char* exe, const char* arguments, const char* workDir) {
    const char* store = getenv("FIRE_OBJECT_STORE");
    long long started = nbNowMs();
    char* out = NULL;
    char* place;
    NbRunResult r;
    if (!store || store[0] != '/' || !(place = nbStorePlace(store, exe, arguments, workDir, &out))) return nbRunCore(exe, arguments, workDir);
    if (nbFileExists(place) && nbCopyRaw(place, out)) {
        memset(&r, 0, sizeof r);
        r.ok = true;
        r.text = strdup("");
        r.ms = nbNowMs() - started;
        utimes(place, NULL);
        free(place); free(out);
        return r;
    }
    r = nbRunCore(exe, arguments, workDir);
    /* (one that says something is run again the next time, so that it says it again) */
    if (r.ok && r.len == 0 && nbFileExists(out)) {
        char* temp = (char*)malloc(strlen(place) + 64);
        char* slash;
        if (!temp) fbOutOfMemory();
        mkdir(store, 0777);
        slash = strrchr(place, '/');
        *slash = 0; mkdir(place, 0777); *slash = '/';
        sprintf(temp, "%s.%lu.%p.tmp", place, (unsigned long)getpid(), (const void*)place);
        if (nbCopyRaw(out, temp) && rename(temp, place) != 0) remove(temp);
        free(temp);
    }
    free(place); free(out);
    return r;
}
#endif
/* Runs a command; one with a key in the object cache is not run (its object is copied), one that is not there and goes through puts its object there. */
static NbRunResult nbRunCached(const NbCommand* k, const char* workDir) {
    NbRunResult r;
    bool kept = false;
    if (k->objKey && ((nbFileExists(k->objKey) && nbCopyRaw(k->objKey, k->obj)) || (k->objKept && (kept = nbFileExists(k->objKept) && nbCopyRaw(k->objKept, k->obj))))) {
        memset(&r, 0, sizeof r);
        r.ok = true;
        r.cached = true;
        r.text = strdup("(the object from the object cache)\n");
        r.len = r.text ? strlen(r.text) : 0;
        if (kept) nbObjectsKeep(k->objKept, k->objKey);
        else if (k->objKept) nbObjectsKeep(k->objKey, k->objKept);
        utimes(k->objKey, NULL);   /* (the newest stay) */
        return r;
    }
    r = nbRun(k->exe, k->args, workDir);
    if (!r.ok && k->plainArgs) {
        /* (it did not compile with the precompiled header of the runtime: once more without it - and the header is not used again, build/pch.c) */
        NbRunResult again = nbRun(k->exe, k->plainArgs, workDir);
        if (again.ok) {
            char note[4400];
            char* text;
            FILE* f;
            snprintf(note, sizeof note, "%s/broken.txt", k->pchDir);
            if ((f = fopen(note, "wb")) != NULL) { if (r.text) fwrite(r.text, 1, r.len, f); fclose(f); }
            snprintf(note, sizeof note, "(the unit did not compile with the precompiled header of the runtime: compiled again without it - the header is not used again, %s/broken.txt)\n", k->pchDir);
            /* (the messages of the failed try only in broken.txt: an "error" in the log would fail a build that went right - MSBuild reads them) */
            text = (char*)malloc(strlen(note) + again.len + 1);
            if (!text) fbOutOfMemory();
            memcpy(text, note, strlen(note));
            memcpy(text + strlen(note), again.text ? again.text : "", again.len);
            again.len += strlen(note);
            text[again.len] = 0;
            free(again.text);
            again.text = text;
            again.ms += r.ms;
        }
        free(r.text);
        r = again;
    }
    if (k->objKey && r.ok && nbFileExists(k->obj)) {
        char temp[4200];
        /* (a name of its own: this process and this command - a worker each) */
        snprintf(temp, sizeof temp, "%s.%lu.%p.tmp", k->objKey, (unsigned long)getpid(), (const void*)k);
        if (nbCopyRaw(k->obj, temp) && rename(temp, k->objKey) != 0) remove(temp);
        if (k->objKept) nbObjectsKeep(k->objKey, k->objKept);
    }
    return r;
}
typedef struct NbObjAged { char* path; long long t, size; } NbObjAged;
static int nbCmpObjAged(const void* a, const void* b) {
    const NbObjAged* x = (const NbObjAged*)a;
    const NbObjAged* y = (const NbObjAged*)b;
    return x->t < y->t ? -1 : x->t > y->t;
}
/* Is it a file of the object store: `ab/<62 hexadecimal digits>`, one being written `....tmp` with it? (The folder is one somebody named: nothing else goes.) */
static bool nbStoreFile(const char* folder, const char* name) {
    size_t n = strlen(name);
    if (strlen(folder) != 2 || strspn(folder, "0123456789abcdef") != 2 || strspn(name, "0123456789abcdef") != 62) return false;
    return n == 62 || (name[62] == '.' && n > 66 && streq0(name + n - 4, ".tmp"));
}
/* Keeps a folder of objects under a size (megabytes in the variable `variable`, default 2048): the objects used last stay. `store`: FIRE_OBJECT_STORE */
static void nbObjectFolderTrim(FcCtx* c, const char* folder, const char* variable, bool store) {
    const char* env = getenv(variable);
    long long limit = (env && atol(env) > 0 ? atol(env) : 2048) * 1024LL * 1024LL, total = 0;
    NbObjAged* all = NULL;
    size_t count = 0, cap = 0, i;
    DIR* d = opendir(folder);
    struct dirent* e;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        const char* sub;
        DIR* sd;
        struct dirent* f;
        if (e->d_name[0] == '.') continue;
        sub = nbCombine(c, folder, e->d_name);
        if (!(sd = opendir(sub))) continue;
        while ((f = readdir(sd)) != NULL) {
            struct stat st;
            char path[4200];
            if (f->d_name[0] == '.' || (store && !nbStoreFile(e->d_name, f->d_name))) continue;
            snprintf(path, sizeof path, "%s/%s", sub, f->d_name);
            if (stat(path, &st) != 0) continue;
            if (count == cap) { cap = cap ? cap * 2 : 256; all = (NbObjAged*)realloc(all, cap * sizeof *all); if (!all) fbOutOfMemory(); }
            all[count].path = strdup(path);
            all[count].t = nbTicks(&st);
            all[count].size = (long long)st.st_size;
            total += all[count].size;
            count++;
        }
        closedir(sd);
    }
    closedir(d);
    if (total > limit && count > 1) qsort(all, count, sizeof *all, nbCmpObjAged);
    for (i = 0; i < count; i++) {
        if (total > limit) { remove(all[i].path); total -= all[i].size; }
        free(all[i].path);
    }
    free(all);
}
static void nbObjectCacheTrim(FcCtx* c, const FgTarget* target) { nbObjectFolderTrim(c, nbObjectCacheFolder(c, target), "FIRE_OBJECT_CACHE_MB", false); }

/* ---- CompileUnits: the units of a split program side by side ---- */
typedef struct NbUnitJobs {
    NbCommand** commands;
    int count;
    const char* workDir;
    NbRunResult* results;
    int next;
    const char* name;   /* the program's */
    pthread_mutex_t lock;
} NbUnitJobs;
/* The status of a build: "Building 5/40: ui.docking", of a module or program in several units "(2 of 8)" */
static void nbBuilding(int phase, int step, int steps, const char* name, int part, int parts) {
    char text[512], of[48];
    if (fcStartsWith(name, "pkg:")) name += 4;
    of[0] = 0;
    if (parts > 1) snprintf(of, sizeof of, " (%d of %d)", part, parts);
    snprintf(text, sizeof text, "%s %d/%d: %s%s", phase == 4 ? "Linking" : "Building", step, steps, name, of);
    fcMonitorStep(phase, text, step, steps);
}
static void* nbUnitWorker(void* arg) {
    NbUnitJobs* j = (NbUnitJobs*)arg;
    for (;;) {
        int i;
        pthread_mutex_lock(&j->lock);
        i = j->next++;
        if (i < j->count) nbBuilding(3, i + 1, j->count + 1, j->name, i + 1, j->count);
        pthread_mutex_unlock(&j->lock);
        if (i >= j->count) return NULL;
        j->results[i] = nbRunCached(j->commands[i], j->workDir);
    }
}
typedef struct NbByName { const char* name; int index; } NbByName;
static int nbCmpByName(const void* a, const void* b) {
    const NbByName* x = *(const NbByName* const*)a;
    const NbByName* y = *(const NbByName* const*)b;
    int r = strcmp(x->name, y->name);
    return r ? r : x->index - y->index;
}
/* Compiles the units of a split program side by side (BuildJobs at a time, the costly ones first); the log gets each command and what it said in the order of the
 * units' names. False: a unit did not compile. */
static bool nbCompileUnits(FcCtx* c, FcList* commands, FcList* units, const char* workDir, const char* name, FcBuf* log) {
    NbUnitJobs j;
    int jobs = nbBuildJobs(), i, threads;
    pthread_t* ts;
    FcList* byName = fcListNew(c);
    bool ok = true;
    long long started = nbNowMs();
    memset(&j, 0, sizeof j);
    j.commands = (NbCommand**)commands->items;
    j.count = commands->count;
    j.workDir = workDir;
    j.name = name;
    j.results = (NbRunResult*)calloc((size_t)commands->count + 1, sizeof(NbRunResult));
    pthread_mutex_init(&j.lock, NULL);
    threads = jobs < commands->count ? jobs : commands->count;
    ts = (pthread_t*)calloc((size_t)threads + 1, sizeof(pthread_t));
    if (!j.results || !ts) fbOutOfMemory();
    fcMonitorThreads = true;
    for (i = 0; i < threads; i++) pthread_create(&ts[i], NULL, nbUnitWorker, &j);
    for (i = 0; i < threads; i++) pthread_join(ts[i], NULL);
    fcMonitorThreads = false;
    pthread_mutex_destroy(&j.lock);
    nbTimeLine("units side by side: %lld ms", nbNowMs() - started);
    for (i = 0; i < commands->count; i++) { NbByName* b = (NbByName*)fcAlloc(c, sizeof *b); b->name = ((FgSplitUnit*)units->items[i])->name; b->index = i; fcListAdd(c, byName, b); }
    if (byName->count > 1) qsort(byName->items, (size_t)byName->count, sizeof(void*), nbCmpByName);
    for (i = 0; i < byName->count; i++) {
        int k = ((NbByName*)byName->items[i])->index;
        nbLogCommand(log, j.commands[k]->exe, j.commands[k]->args);
        nbAppendRun(log, &j.results[k]);
    }
    for (i = 0; i < commands->count; i++) if (!j.results[i].ok) ok = false;
    if (nbTimes()) {
        long long cpu = 0, longest = 0;
        int fromCache = 0;
        const char* longestName = "";
        for (i = 0; i < byName->count; i++) {
            int k = ((NbByName*)byName->items[i])->index;
            if (j.results[k].cached) { nbTimeLine("unit %s: from the object cache", ((NbByName*)byName->items[i])->name); fromCache++; continue; }
            nbTimeLine("unit %s: %lld ms (cpu %lld ms)", ((NbByName*)byName->items[i])->name, j.results[k].ms, j.results[k].cpuMs);
            cpu += j.results[k].cpuMs;
            if (j.results[k].ms > longest) { longest = j.results[k].ms; longestName = ((NbByName*)byName->items[i])->name; }
        }
        nbTimeLine("units: %d (%d compiled, %d from the object cache), cpu %lld ms, longest %lld ms (%s), %d at a time", commands->count, commands->count - fromCache, fromCache,
            cpu, longest, longestName, threads);
    }
    free(j.results);
    free(ts);
    return ok;
}

/* ---- Build (linkage "source") ---- */
/* (build/provider.c, build/peres.c, build/bootimage.c) */
static NbToolchain* nbToolchainRequire(FcCtx* c, NbToolchain* wanted, const char* reason);
static void nbApplyPeMetadata(FcCtx* c, const char* exe, const FcAsmInfo* info, const FgTarget* target, bool ownResources, FcBuf* log);
static const char* nbAfterLink(FcCtx* c, const NbToolchain* toolchain, const FgTarget* target, const char* exe);
typedef struct NbResult { bool ok; const char* output; const char* log; const char* error; bool config; } NbResult;   /* error: the diagnostic of a failed build (NULL: none); config: of the configuration (E7003) */
typedef struct NbBuild {
    const char* path;           /* the source */
    const char* prelude;
    const char* storeRoot;
    bool strict;
    int mode;                   /* -1: the source decides */
    int floatWidth, intWidth;   /* 0: none */
    bool keepSources;
    /* a dry run (`forge-c buildplan`): the files are written and the commands planned, nothing runs; plan gets what nbDumpBuildPlan prints */
    bool dryRun;
    FcBuf* plan;
    /* a project (project/): the link of its plan instead of the one file `path` (NULL: the file) */
    FcLinked* (*link)(FcCtx* c, const struct NbBuild* b, const FgOptions* o, FcNatives** registry, const char* kind);
    void* project;
    /* the store of the generator gets the natives of the project (ProjectNativeOverlay, project/): NULL none */
    void (*overlay)(FcCtx* c, const struct NbBuild* b, FcStore* store);
    /* a project: the link of its plan for the VM (a plugin's bytecode, build/plugin.c) and its name (NULL: the file) */
    FcLinked* (*vmLink)(FcCtx* c, const struct NbBuild* b, FcNatives** registry, FcStore** store);
    const char* projectName;
    /* `forge prepare-headers` (build/pch.c): the files written and the commands planned, then only the precompiled headers of the units built */
    bool pchOnly;
    /* a project (project/command.c, pjBuildFolders): where `keepSources` leaves the C of the program (NULL: <output>.src) and the folder of the objects of
     * this type of build, obj/<arch>/release/ ... (NULL: none, only the object cache of the user) */
    const char* sourcesDir;
    const char* objectsDir;
    /* (a debug build of a project: its C is compiled in this folder instead of one in the temporary files - the debug information names the folder, so only
     * then an object fits again; it goes after the build) */
    const char* debugDir;
} NbBuild;
/* the program's name in the status: its project's, else its file's */
static const char* nbStatusName(FcCtx* c, const NbBuild* b, const char* exe) {
    const char* file = fcBaseName(exe);
    const char* dot = strrchr(file, '.');
    return b->projectName && *b->projectName ? b->projectName : dot && dot > file ? fcStrN(c, file, (size_t)(dot - file)) : file;
}
static int nbUnitOrderCmp(const void* a, const void* b);
static bool nbUnitOrderNatives;
static const char* nbTempPath(FcCtx* c) {
#ifdef _WIN32
    char buf[(MAX_PATH + 2) * 3];
    wchar_t w[MAX_PATH + 2];
    DWORD n = GetTempPathW(MAX_PATH + 2, w);   /* (Path.GetTempPath: TMP, TEMP, USERPROFILE, the Windows folder - with its separator) */
    if (n == 0 || n >= MAX_PATH + 2 || !fwNarrow(w, buf, sizeof buf)) return "C:/Windows/Temp/";
    fwSlashes(buf);
    n = (DWORD)strlen(buf);
    return n > 0 && buf[n - 1] == '/' ? fcStr(c, buf) : fcFmt(c, "%s/", buf);
#endif
    const char* t = getenv("TMPDIR");
    if (t && *t) return t[strlen(t) - 1] == '/' ? t : fcFmt(c, "%s/", t);
    return "/tmp/";
}
static NbResult nbBuild(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output);
/* the folder the C of a build is written to and compiled in */
static const char* nbWorkDir(FcCtx* c, const NbBuild* b, const char* exe) {
    if (!b->dryRun && (b->keepSources ? b->sourcesDir : nbObjectsDebugRoot)) {
        const char* dir = b->keepSources ? b->sourcesDir : nbObjectsDebugRoot;
        nbDeleteTree(c, dir);   /* (of the build before) */
        return dir;
    }
    return b->keepSources && !b->dryRun ? fcFmt(c, "%s.src", exe) : fcFmt(c, "%sfire-native-%s", nbTempPath(c), nbGuid(c));
}
static bool nbBuildLinkage(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output, NbResult* r);
/* The plan of a dry run: the commands with the folder of the build and the program in neutral form, the key, the files of the folder with their hashes. */
static const char* nbPlanNote;   /* the line of the C++ fallback (CppFallback) before the log of the plan, NULL: none */
static void nbWritePlan(FcCtx* c, FcBuf* plan, const NbToolchain* t, const char* log, FcList* commands, const char* key, const char* workDir, const char* exe) {
    FcList* files = nbSortedFiles(c, workDir, true);
    int i;
    fcBufFmt(plan, "toolchain %s\n", nbKind(t));
    if (nbPlanNote) log = fcFmt(c, "%s\n%s", nbPlanNote, log);
    if (*log) { fcBufStr(plan, "log\n"); fcOut8(plan, fgReplace(c, log, workDir, "<build>")); }
    for (i = 0; i < commands->count; i++) {
        NbCommand* k = (NbCommand*)commands->items[i];
        /* (the precompiled header of the units, build/pch.c: in the native cache) */
        fcBufFmt(plan, "command %s %s\n", k->exe, fgReplace(c, fgReplace(c, fgReplace(c, k->args, exe, "<program>"), workDir, "<build>"), nbNativeCacheRoot(c), "<native-cache>"));
    }
    fcBufFmt(plan, "key %s\n", key ? key : "none");
    for (i = 0; i < files->count; i++) {
        size_t n = 0;
        uint8_t* data = fbReadFile(nbCombine(c, workDir, (const char*)files->items[i]), &n);
        FcSha256 h;
        fcShaInit(&h);
        if (data) fcShaUpdate(&h, data, n);
        free(data);
        fcBufFmt(plan, "file %s %s\n", (const char*)files->items[i], fcShaHex(c, &h));
    }
}
static int nbUnitOrderCmp(const void* a, const void* b) {
    const FgSplitUnit* x = *(const FgSplitUnit* const*)a;
    const FgSplitUnit* y = *(const FgSplitUnit* const*)b;
    bool nx = nbUnitOrderNatives && x->kind == SUK_Natives, ny = nbUnitOrderNatives && y->kind == SUK_Natives;
    if (nx != ny) return nx ? -1 : 1;
    if (x->cost != y->cost) return x->cost > y->cost ? -1 : 1;
    return 0;
}
/* a stable sort (OrderByDescending ... ThenByDescending): insertion */
static void nbStableSort(FcList* l, int (*cmp)(const void*, const void*)) {
    int i, k;
    for (i = 1; i < l->count; i++) {
        void* x = l->items[i];
        for (k = i; k > 0 && cmp(&l->items[k - 1], &x) > 0; k--) l->items[k] = l->items[k - 1];
        l->items[k] = x;
    }
}
/* ---- `native.units` of packages (forge-c): C files compiled on their own and linked into the program ----
 * A package names in `units` C files that are no part of the generated program (packages/forge: libforge as one file, `forge amalgamate`): each is
 * compiled to an object of its own (with the C compiler and the options of the program - its own macros and names stay in it) and linked in; the program
 * gets the define FIRE_PKG_UNITS_<IMPORT> (upper case, letters and digits), so its bridge knows that the unit is there. In the order of the imports' keys. */
typedef struct NbPkgUnit { const char* import; const char* file; const char* name; } NbPkgUnit;
static const char* nbUnitName(FcCtx* c, const char* import, int index, bool upper) {
    char* r = (char*)fcStr(c, import);
    char* p;
    for (p = r; *p; p++) {
        if (*p >= 'a' && *p <= 'z') { if (upper) *p = (char)(*p - 32); }
        else if (!((*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))) *p = '_';
    }
    return index > 0 ? fcFmt(c, "%s_%d", r, index + 1) : r;
}
static FcList* nbPackageUnits(FcCtx* c, FcStore* store, FcDict* instImports, const FcLinked* linked) {
    FcList* r = fcListNew(c);
    FcList* keys = fcListNew(c);
    int i, k;
    FC_DICT_EACH(linked->nativeImports, e) if (fcStartsWith((const char*)e->key, "pkg:")) fcListAdd(c, keys, (void*)e->key);
    if (keys->count > 1) qsort(keys->items, (size_t)keys->count, sizeof(void*), fcCmpOrdinal);
    for (i = 0; i < keys->count; i++) {
        FcPkgImport* pi = fcStoreFindKey(c, store, (const char*)keys->items[i]);
        FgInstImport* x = pi ? fgInstalledImport(c, instImports, pi) : NULL;
        if (!x || !x->native || !x->native->units) continue;
        for (k = 0; k < x->native->units->count; k++) {
            NbPkgUnit* u = (NbPkgUnit*)fcAlloc(c, sizeof *u);
            u->import = x->name;
            u->file = fgPkgFile(c, x->dir, (const char*)x->native->units->items[k]);
            u->name = fcFmt(c, "fire_unit_%s.c", nbUnitName(c, x->name, k, false));
            fcListAdd(c, r, u);
        }
    }
    return r;
}
/* the units of one library module of linkage static/shared (build/linkage.c): those of its import when the module is a package (`pkg:<import>`) */
static FcList* nbModuleUnits(FcCtx* c, FcStore* store, FcDict* instImports, const char* module) {
    FcList* r = fcListNew(c);
    FcPkgImport* pi = module && fcStartsWith(module, "pkg:") ? fcStoreFindKey(c, store, module) : NULL;
    FgInstImport* x = pi ? fgInstalledImport(c, instImports, pi) : NULL;
    int k;
    if (!x || !x->native || !x->native->units) return r;
    for (k = 0; k < x->native->units->count; k++) {
        NbPkgUnit* u = (NbPkgUnit*)fcAlloc(c, sizeof *u);
        u->import = x->name;
        u->file = fgPkgFile(c, x->dir, (const char*)x->native->units->items[k]);
        u->name = fcFmt(c, "fire_unit_%s.c", nbUnitName(c, x->name, k, false));
        fcListAdd(c, r, u);
    }
    return r;
}
/* -fwrapv for the units of packages: libforge.c (packages/forge) is forge.c, whose C counts on signed overflow wrapping around - every build of forge.c has the
 * switch (forge.c). msvc has none and needs none (it does not optimise on signed overflow the way gcc and clang do), tcc does not optimise on it. */
static void nbUnitWrapv(FcCtx* c, NbToolchain* ut) {
    const char* kind = nbKind(ut);
    if ((streq0(kind, "gcc") || streq0(kind, "clang") || streq0(kind, "emscripten")) && !fcListHasStr(ut->args, "-fwrapv")) fcListAdd(c, ut->args, (void*)"-fwrapv");
}
/* the toolchain that compiles units: the options of the build without warnings (the package's code); for a shared library position-independent and with
 * hidden symbols where the compiler has them (as pkglib.c builds them into the library of the package for the VM) */
static NbToolchain* nbUnitToolchain(FcCtx* c, const NbToolchain* t, bool shared) {
    NbToolchain* ut = (NbToolchain*)fcAlloc(c, sizeof *ut);
    const char* kind = nbKind(t);
    *ut = *t;
    ut->args = t->args ? fcListCopy(c, t->args) : fcListNew(c);
    if (!fcListHasStr(ut->args, streq0(kind, "msvc") ? "/w" : "-w")) fcListAdd(c, ut->args, (void*)(streq0(kind, "msvc") ? "/w" : "-w"));
    if (shared && !streq0(kind, "msvc")) fcListAdd(c, ut->args, (void*)"-fPIC");
    if (shared && !streq0(kind, "msvc") && !streq0(kind, "tcc")) fcListAdd(c, ut->args, (void*)"-fvisibility=hidden");
    nbUnitWrapv(c, ut);
    return ut;
}
/* the toolchain with the defines FIRE_PKG_UNITS_<IMPORT> of the units (a copy) */
static NbToolchain* nbWithUnitDefines(FcCtx* c, NbToolchain* t, FcList* units) {
    NbToolchain* r;
    int i;
    if (!units || units->count == 0) return t;
    r = (NbToolchain*)fcAlloc(c, sizeof *r);
    *r = *t;
    r->args = t->args ? fcListCopy(c, t->args) : fcListNew(c);
    for (i = 0; i < units->count; i++) {
        const NbPkgUnit* u = (const NbPkgUnit*)units->items[i];
        const char* flag = fcFmt(c, "%sFIRE_PKG_UNITS_%s", streq0(nbKind(t), "msvc") ? "/D" : "-D", nbUnitName(c, u->import, 0, true));
        if (!fcListHasStr(r->args, flag)) fcListAdd(c, r->args, (void*)flag);
    }
    return r;
}

/* ---- Win32 resources: the .rc and .res files of a project with the action build (docs/tools/projects.md "Build actions") ----
 * A program for Windows gets them linked in: a .rc compiled by the resource compiler of the toolchain - msvc: rc.exe (to a .res, which cl hands to the linker),
 * gcc (MinGW): windres next to the C compiler with its prefix (x86_64-w64-mingw32-windres; to a COFF object), clang: llvm-rc next to clang (a .res for
 * lld-link), else windres -, a .res linked as it is (gcc: through windres to a COFF object). The outputs are in the build folder (fire_res<i>_<name>.res /
 * .res.o: the key of the program cache covers them; the object cache does not look at them - nbObjectSource). Another target, or a toolchain that cannot
 * link them (tcc, watcom, custom): a line in the log, no error.
 * The icon and the version info of the program's settings (`icon`, `version`, `name`, ... - #icon, #version, ... of a file) go the same way: forge writes
 * them as fire_project.rc into the build folder (build/peres.c nbPeProjectRc) and compiles it with the same resource compiler, last of the resources -
 * what the program's own resources define wins (nbPeOwnResources: their version info, their icon group 1; the generated .rc then leaves that out). Only
 * where no resource compiler is found (or the toolchain has none) are they written after the link, with UpdateResource on Windows (nbApplyPeMetadata).
 * The icons of the project's file types (`fileTypes`: the .ico of each, else its .png) go into the same fire_project.rc, each an icon group with the ID of
 * the type (`iconId`, else 101 + its index: `program.exe,-<ID>` in the registry) - an ID the own resources give an icon group keeps theirs. Without a
 * resource compiler they are not written (UpdateResource writes only the icon and the version info). */
typedef struct NbResources { FcList* commands; FcList* objects; FcBuf log; const char* error; bool project; /* the settings' icon and version are in them */
    FcList* embeds; int embedded; const char* probe; bool coff; } NbResources;   /* (build/embedres.c: the large resources of the program, how many of `objects` are theirs) */
typedef struct NbEmbed { const FcResourceEntry* entry; const char* symbol; const char* file; bool incbin; } NbEmbed;
static void nbExternResources(FcLinked* linked, const char* kind, const FgTarget* target);
static void nbResourcesEmbed(FcCtx* c, NbResources* r, const FcLinked* linked, const NbToolchain* t, const FgTarget* target, const char* workDir);
static const char* nbWriteEmbeds(FcCtx* c, const NbResources* r, bool objects);
static void pjNbWin32Notes(FcCtx* c, const NbBuild* b, FcBuf* log);
static FcList* pjNbWin32Resources(FcCtx* c, const NbBuild* b);   /* (project/command.c: the files of the project of the build, NULL: none) */
/* (build/peres.c) */
typedef struct NbPeTypeIcon NbPeTypeIcon;
static const char* nbPeProjectRc(FcCtx* c, const FcAsmInfo* info, bool version, bool icon, FcList* typeIcons, const char* workDir, FcBuf* log, const char** iconsRes);
static void nbPeOwnResources(FcCtx* c, FcList* files, bool* version, bool* icon1, FcDict* iconIds);
static FcList* nbTypeIconsFor(FcCtx* c, const NbBuild* b, FcDict* ownIds, FcBuf* log);
/* (build/desktop.c: the desktop entry of a program with a window for Linux) */
static void nbDesktopEntry(FcCtx* c, const NbBuild* b, const char* exe, const FcAsmInfo* info, const FgTarget* target, FcBuf* log);
/* A tool of the toolchain: next to the compiler, with the compiler's prefix when it has one (x86_64-w64-mingw32-gcc: x86_64-w64-mingw32-windres), else on the
 * PATH (NULL: not found) */
static const char* nbToolBeside(FcCtx* c, const char* compiler, const char* tool) {
    const char* prefix = "";
    if (compiler) {
        const char* dir = nbDirName(c, compiler);
        const char* file = nbFileName(compiler);
        const char* ext = nbEndsWithI(file, ".exe") ? ".exe" : "";
        const char* stem = *ext ? fcStrN(c, file, strlen(file) - 4) : file;
        static const char* const drivers[] = { "-gcc", "-g++", "-cc", "-c++", "-clang", "-clang++" };
        const char* found;
        int i;
        for (i = 0; i < 6; i++) if (fcEndsWith(stem, drivers[i])) prefix = fcStrN(c, stem, strlen(stem) - strlen(drivers[i]) + 1);
        if (*dir && nbFileExists(found = nbCombine(c, dir, fcFmt(c, "%s%s%s", prefix, tool, ext)))) return found;
        if (*prefix && (found = nbFindProgram(c, fcFmt(c, "%s%s", prefix, tool))) != NULL) return found;
        if (*prefix) return NULL;   /* (a cross toolchain: not the windres of the machine) */
    }
    return nbFindProgram(c, tool);
}
static const char* nbWindresFor(FcCtx* c, const NbToolchain* t) {
    const char* cc = nbFindC(c, t);
    return nbToolBeside(c, cc ? cc : nbEffectiveCCompiler(c, t), "windres");
}
/* The resources of the build: the commands that compile them (to run before the link) and the files the link gets. info: the program's settings (the
 * generated .rc; NULL: none). */
static NbResources nbResourcesFor(FcCtx* c, const NbBuild* b, const NbToolchain* t, const FgTarget* target, const char* workDir, const FcAsmInfo* info) {
    NbResources r;
    FcList* files = pjNbWin32Resources(c, b);
    int count = files ? files->count : 0;
    const char* kind = nbKind(t);
    const char* rc = NULL;          /* the resource compiler (NULL: not found) */
    const char* rcKind = NULL;      /* "rc" (rc.exe, llvm-rc: a .res) or "windres" (a COFF object) */
    bool found;                     /* the resource compiler is there (not the name a dry run plans with) */
    int i;
    memset(&r, 0, sizeof r);
    r.commands = fcListNew(c);
    r.objects = fcListNew(c);
    fcBufStr(&r.log, "");
    if (!streq0(target->platform, "windows")) {
        if (count > 0) fcBufFmt(&r.log, "Win32 resources (%d): not for the target '%s' - left out.\n", count, target->name);
        return r;
    }
    if (streq0(kind, "msvc")) {
        rcKind = "rc";
#ifdef _WIN32
        rc = nbFindProgram(c, "rc");
#else
        /* (not on Windows - msvc through wrappers: only the rc beside cl; an "rc" on the PATH here is another program - the shell of Plan 9, an npm tool) */
        {
            const char* cl = nbFindC(c, t);
            const char* dir = cl ? nbDirName(c, cl) : "";
            rc = *dir && nbFileExists(nbCombine(c, dir, "rc")) ? nbCombine(c, dir, "rc") : NULL;
        }
#endif
    }
    else if (streq0(kind, "clang")) {
        const char* cc = nbFindC(c, t);
        if ((rc = nbToolBeside(c, cc ? cc : nbEffectiveCCompiler(c, t), "llvm-rc")) != NULL) rcKind = "rc";
        else if ((rc = nbWindresFor(c, t)) != NULL) rcKind = "windres";
        else rcKind = "rc";
    } else if (streq0(kind, "gcc")) { rcKind = "windres"; rc = nbWindresFor(c, t); }
    else {
        if (count > 0) fcBufFmt(&r.log, "Win32 resources (%d): the toolchain '%s' does not link them - left out (build with msvc, MinGW or clang).\n", count, kind);
        return r;
    }
    pjNbWin32Notes(c, b, &r.log);
    found = rc != NULL;
    if (!rc && b->dryRun) rc = streq0(kind, "msvc") ? "rc" : streq0(kind, "clang") ? "llvm-rc" : "windres";
    for (i = 0; i < count; i++) {
        const char* file = (const char*)files->items[i];
        const char* name = fcBaseName(file);
        const char* stem = fcFmt(c, "fire_res%d_%s", i + 1, nbChangeExtension(c, name, ""));
        bool isRc = nbEndsWithI(file, ".rc");
        const char* out;
        if (!isRc && !nbEndsWithI(file, ".res")) { fcBufFmt(&r.log, "Win32 resource '%s': not a .rc or .res file - left out.\n", file); continue; }
        if (!rc) {
            r.error = fcFmt(c, "The resource compiler for '%s' was not found (%s): the Win32 resources of the project (%s) cannot be compiled.", kind,
                streq0(kind, "msvc") ? "rc.exe of the Windows SDK - a developer prompt of Visual Studio" : streq0(kind, "clang") ? "llvm-rc or windres" : "windres of MinGW", name);
            return r;
        }
        if (streq0(rcKind, "rc")) {
            out = nbCombine(c, workDir, fcFmt(c, "%s.res", stem));
            if (isRc) fcListAdd(c, r.commands, nbCommand(c, rc, fcFmt(c, "%s/I \"%s\" /FO \"%s\" \"%s\"", streq0(kind, "msvc") ? "/nologo " : "", nbDirName(c, file), out, file)));
            else if (!b->dryRun && !nbCopyFile(c, file, out)) { r.error = fcFmt(c, "The Win32 resource '%s' cannot be read.", file); return r; }
        } else {
            out = nbCombine(c, workDir, fcFmt(c, "%s.o", stem));
            fcListAdd(c, r.commands, nbCommand(c, rc, isRc ? fcFmt(c, "--input-format=rc --output-format=coff -I \"%s\" -i \"%s\" -o \"%s\"", nbDirName(c, file), file, out)
                : fcFmt(c, "--input-format=res --output-format=coff -i \"%s\" -o \"%s\"", file, out)));
        }
        fcListAdd(c, r.objects, (void*)out);
    }
    if (r.objects->count > 0) fcBufFmt(&r.log, "Win32 resources: %d linked into the program.\n", r.objects->count);
    /* the icon and the version info of the settings: a generated .rc, what the own resources define left out (a dry run plans it with the name of the
     * resource compiler only when the own resources need one too) */
    if (info) {
        bool ownVersion = false, ownIcon = false;
        const char* generated;
        const char* iconsRes = NULL;
        if (!found && !(rc && r.objects->count > 0)) {
            fcBufFmt(&r.log, "No resource compiler for '%s' (%s): the icon and version info of the program are written after the link (Windows only).\n", kind,
                streq0(kind, "msvc") ? "rc.exe" : streq0(kind, "clang") ? "llvm-rc or windres" : "windres");
            return r;
        }
        FcDict* ownIds = fcDictNew(c, FC_KEY_STR);
        nbPeOwnResources(c, files, &ownVersion, &ownIcon, ownIds);
        if (ownVersion) fcBufStr(&r.log, "The Win32 resources of the program have version info: the project's is not written.\n");
        if (ownIcon && info->iconPath && *info->iconPath) fcBufStr(&r.log, "The Win32 resources of the program have the icon 1: the project's icon is not written.\n");
        r.project = true;
        generated = nbPeProjectRc(c, info, !ownVersion, !ownIcon, nbTypeIconsFor(c, b, ownIds, &r.log), workDir, &r.log, &iconsRes);
        if (generated) {
            const char* out = nbCombine(c, workDir, streq0(rcKind, "rc") ? "fire_project.res" : "fire_project.o");
            /* (llvm-rc does not take the #pragma code_page of the file: UTF-8 by /C 65001) */
            if (streq0(rcKind, "rc")) fcListAdd(c, r.commands, nbCommand(c, rc, fcFmt(c, "%s/I \"%s\" /FO \"%s\" \"%s\"", streq0(kind, "msvc") ? "/nologo " : "/C 65001 ", workDir, out, generated)));
            else fcListAdd(c, r.commands, nbCommand(c, rc, fcFmt(c, "--input-format=rc --output-format=coff -I \"%s\" -i \"%s\" -o \"%s\"", workDir, generated, out)));
            fcListAdd(c, r.objects, (void*)out);
            fcBufStr(&r.log, "The version info of the program: fire_project.rc, compiled with the resources.\n");
        }
        if (iconsRes) {
            /* (the icons as a .res forge wrote: rc.exe does not take raw icon resources from a .rc - build/peres.c; link.exe and lld take the .res, windres
             * makes COFF of it) */
            if (streq0(rcKind, "rc")) fcListAdd(c, r.objects, (void*)iconsRes);
            else {
                const char* out = nbCombine(c, workDir, "fire_project_icons.o");
                fcListAdd(c, r.commands, nbCommand(c, rc, fcFmt(c, "--input-format=res --output-format=coff -i \"%s\" -o \"%s\"", iconsRes, out)));
                fcListAdd(c, r.objects, (void*)out);
            }
            fcBufStr(&r.log, "The icons of the program: fire_project_icons.res, linked with the resources.\n");
        }
    }
    return r;
}
/* Runs the commands of the resources (one after the other: a resource compiler is quick); false: one failed (r->error says so). */
static bool nbRunResources(FcCtx* c, NbResources* r, const char* workDir, FcBuf* log) {
    const char* problem = nbWriteEmbeds(c, r, false);
    int i;
    for (i = 0; i < r->commands->count; i++) {
        NbCommand* k = (NbCommand*)r->commands->items[i];
        NbRunResult run;
        nbLogCommand(log, k->exe, k->args);
        run = nbRun(k->exe, k->args, workDir);
        nbAppendRun(log, &run);
        if (!run.ok) {
            r->error = i == r->commands->count - 1 && r->embeds ? "The compiler could not translate the large resources of the program (see the build log)."
                : "The resource compiler reported errors in the Win32 resources of the project (see the build log).";
            return false;
        }
    }
    if (!problem) problem = nbWriteEmbeds(c, r, true);
    if (problem) { r->error = fcFmt(c, "The large resources of the program: %s.", problem); return false; }
    return true;
}
/* The arguments of the link with the resources: msvc after /link (link.exe takes a .res as it is), the others among the inputs. */
static const char* nbLinkArgsWithResources(FcCtx* c, const char* kind, const char* args, FcList* objects) {
    FcBuf b = {0};
    const char* at;
    int i;
    if (!objects || objects->count == 0) return args;
    fcBufStr(&b, "");
    for (i = 0; i < objects->count; i++) fcBufFmt(&b, " \"%s\"", (const char*)objects->items[i]);
    if (streq0(kind, "msvc")) {
        if ((at = strstr(args, " /link")) != NULL) return fcFmt(c, "%.*s /link%s%s", (int)(at - args), args, fcBufDone(c, &b), at + 6);
        return fcFmt(c, "%s /link%s", args, fcBufDone(c, &b));
    }
    return fcFmt(c, "%s%s", args, fcBufDone(c, &b));
}

/* ---- the project of the ESP8266_RTOS_SDK (docs/targets/esp8266.md) ----
 * The toolchain esp-idf writes the program as a component. For the target esp8266 it writes the project around it as well: `-o <folder>` is the project (the
 * component is <folder>/main), `-o <project>/main` a project that is there (the component only, the project's files are written when they are missing). What is
 * written is the minimum that `idf.py build flash` needs: CMakeLists.txt, sdkconfig.defaults and the partition tables of 1, 2 and 4 MB of flash. Files that exist
 * are never overwritten (they are the user's: the flash size, the pins' defines, the SPIFFS partition). */
static bool nbIsEsp8266Project(const FgTarget* target, const NbToolchain* toolchain) {
    return target && streq0(target->platform, "esp8266") && toolchain->layout && streq0(toolchain->layout, "idf-component");
}
/* the folder of the component for `-o output`, and the project's folder in *project */
static const char* nbEsp8266Component(FcCtx* c, const char* output, const char** project) {
    const char* directory = fcFullPath(c, ".", output);
    size_t n = strlen(directory);
    while (n > 1 && (directory[n - 1] == '/' || directory[n - 1] == '\\')) n--;
    directory = fcStrN(c, directory, n);
    if (streq0(nbFileName(directory), "main")) { *project = nbDirName(c, directory); return directory; }
    *project = directory;
    return nbCombine(c, directory, "main");
}
static void nbWriteIfMissing(FcCtx* c, const char* path, const char* text, FcBuf* log, const char* project) {
    if (nbFileExists(path)) return;
    nbWriteText(c, path, text);
    fcBufFmt(log, "%s: written (%s)\n", nbFileName(path), project);
}
/* A file forge wrote in an earlier version (`before`, exactly as it was written) is brought up to `text`; a file that differs (the user's) stays. */
static void nbWriteOrUpdate(FcCtx* c, const char* path, const char* text, const char* before, FcBuf* log, const char* project) {
    size_t len = 0;
    uint8_t* data;
    bool same;
    if (!nbFileExists(path)) { nbWriteIfMissing(c, path, text, log, project); return; }
    data = fbReadFile(path, &len);
    same = data && len == strlen(before) && memcmp(data, before, len) == 0;
    free(data);
    if (!same) return;
    nbWriteText(c, path, text);
    fcBufFmt(log, "%s: updated (%s)\n", nbFileName(path), project);
}
/* The sdkconfig of the project (written by idf.py from sdkconfig.defaults the first time; later builds keep what it says): fire needs the full printf of newlib
 * - the nano printf, the SDK's default, has no 64-bit integers ("%lld" gives "ld" and shifts the arguments after it) and no floats. A sdkconfig that has the
 * nano printf on gets it off (the runtime stops the build with #error otherwise, platform/esp8266/fire_platform.h); idf.py configures anew when it changed. */
static void nbEsp8266FullPrintf(FcCtx* c, const char* project, FcBuf* log) {
    static const char on[] = "CONFIG_NEWLIB_NANO_FORMAT=y";
    static const char off[] = "# CONFIG_NEWLIB_NANO_FORMAT is not set";
    const char* path = nbCombine(c, project, "sdkconfig");
    size_t len = 0, k;
    uint8_t* data;
    if (!nbFileExists(path) || !(data = fbReadFile(path, &len))) return;
    for (k = 0; k + sizeof on - 1 <= len; k++) {
        size_t e = k + sizeof on - 1;
        if ((k == 0 || data[k - 1] == '\n') && memcmp(data + k, on, sizeof on - 1) == 0 && (e == len || data[e] == '\n' || data[e] == '\r')) {
            FcBuf b = {0};
            fcBufPut(&b, (const char*)data, k);
            fcBufStr(&b, off);
            fcBufPut(&b, (const char*)data + e, len - e);
            nbWriteBytes(c, path, b.p, b.len);   /* (the bytes as they are: the line endings of the machine that wrote it stay) */
            fcBufFree(&b);
            fcBufStr(log, "sdkconfig: CONFIG_NEWLIB_NANO_FORMAT turned off (fire needs the full printf of newlib: 64-bit integers, floats)\n");
            break;
        }
    }
    free(data);
}
static void nbWriteEsp8266Project(FcCtx* c, const char* project, const FgTarget* target, FcBuf* log) {
    char name[64];
    const char* base = nbFileName(project);
    size_t i, n = 0;
    for (i = 0; base[i] && n < sizeof name - 1; i++) {
        char ch = base[i];
        name[n++] = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ? ch : '_';
    }
    name[n] = 0;
    if (!n || streq0(name, "main")) strcpy(name, "fire_program");
    nbMkdirs(c, project);
    /* (ESP-IDF - the SDK of the ESP32 family - cannot build the project, and its idf.py fails late with a missing header: the project stops at once with what
     * is wrong. A CMakeLists.txt forge wrote before this check, unchanged, gets it; one the user changed stays.) */
    nbWriteOrUpdate(c, nbCombine(c, project, "CMakeLists.txt"), fcFmt(c,
        "# Generated by fire.Native for target '%s': an ESP8266_RTOS_SDK project (IDF_PATH: the folder of the SDK). The program is the component main/.\n"
        "#   idf.py build flash monitor          (idf.py -p /dev/ttyUSB0 flash)\n"
        "cmake_minimum_required(VERSION 3.5)\n"
        "# (only ESP8266_RTOS_SDK builds it - the SDK with components/esp8266; ESP-IDF is for the ESP32 family)\n"
        "file(TO_CMAKE_PATH \"$ENV{IDF_PATH}\" FIRE_SDK)\n"
        "if(NOT EXISTS \"${FIRE_SDK}/components/esp8266\")\n"
        "    message(FATAL_ERROR \"The target esp8266 needs ESP8266_RTOS_SDK, but IDF_PATH is '${FIRE_SDK}' - that is no ESP8266_RTOS_SDK (ESP-IDF builds only the \"\n"
        "        \"ESP32 family). Run idf.py of ESP8266_RTOS_SDK (after its export.sh), or in spark set the folder of ESP8266_RTOS_SDK in Options > Boards.\")\n"
        "endif()\n"
        "include($ENV{IDF_PATH}/tools/cmake/project.cmake)\n"
        "project(%s)\n", target->name, name),
        fcFmt(c,
        "# Generated by fire.Native for target '%s': an ESP8266_RTOS_SDK project (IDF_PATH: the folder of the SDK). The program is the component main/.\n"
        "#   idf.py build flash monitor          (idf.py -p /dev/ttyUSB0 flash)\n"
        "cmake_minimum_required(VERSION 3.5)\n"
        "include($ENV{IDF_PATH}/tools/cmake/project.cmake)\n"
        "project(%s)\n", target->name, name), log, "the project");
    /* (a sdkconfig.defaults forge wrote before the printf line, unchanged, gets it; one the user changed stays - nbEsp8266FullPrintf fixes the sdkconfig) */
    nbWriteOrUpdate(c, nbCombine(c, project, "sdkconfig.defaults"), fcFmt(c,
        "# Generated by fire.Native for target '%s': what a fire program on an ESP8266 wants differently from the defaults of the SDK.\n"
        "# Flash: 4 MB with partitions.4MB.csv. A module with 1 or 2 MB: CONFIG_ESPTOOLPY_FLASHSIZE_1MB=y (2MB) and the partition table of that size.\n"
        "CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y\n"
        "CONFIG_ESPTOOLPY_FLASHMODE_DIO=y\n"
        "CONFIG_ESPTOOLPY_FLASHFREQ_40M=y\n"
        "CONFIG_PARTITION_TABLE_CUSTOM=y\n"
        "CONFIG_PARTITION_TABLE_CUSTOM_FILENAME=\"partitions.4MB.csv\"\n"
        "CONFIG_PARTITION_TABLE_FILENAME=\"partitions.4MB.csv\"\n"
        "# 80 MHz is the default of the chip; 160 MHz makes a program about twice as fast at a higher current (and a hotter chip)\n"
        "CONFIG_ESP8266_DEFAULT_CPU_FREQ_80=y\n"
        "# the console: 115200 baud like the ESP32 (the ROM of the chip says its first lines at 74880 baud, they look garbled at this speed)\n"
        "CONFIG_ESP_CONSOLE_UART_BAUDRATE=115200\n"
        "# the full printf of newlib: fire formats 64-bit integers (%%lld) and floats with it; the nano printf of the SDK's defaults writes \"ld\" for them\n"
        "# (and the debugger's hello is no JSON then: spark never connects)\n"
        "# CONFIG_NEWLIB_NANO_FORMAT is not set\n"
        "# -Os: the flash and the RAM are small\n"
        "CONFIG_COMPILER_OPTIMIZATION_LEVEL_RELEASE=y\n"
        "# The 80 KB of RAM: fewer sockets (a fire program with `net` needs a few), smaller TLS records (a server that sends 16 KB records does not work with them)\n"
        "CONFIG_LWIP_MAX_SOCKETS=6\n"
        "CONFIG_MBEDTLS_ASYMMETRIC_CONTENT_LEN=y\n"
        "CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN=4096\n"
        "CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN=2048\n", target->name), fcFmt(c,
        "# Generated by fire.Native for target '%s': what a fire program on an ESP8266 wants differently from the defaults of the SDK.\n"
        "# Flash: 4 MB with partitions.4MB.csv. A module with 1 or 2 MB: CONFIG_ESPTOOLPY_FLASHSIZE_1MB=y (2MB) and the partition table of that size.\n"
        "CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y\n"
        "CONFIG_ESPTOOLPY_FLASHMODE_DIO=y\n"
        "CONFIG_ESPTOOLPY_FLASHFREQ_40M=y\n"
        "CONFIG_PARTITION_TABLE_CUSTOM=y\n"
        "CONFIG_PARTITION_TABLE_CUSTOM_FILENAME=\"partitions.4MB.csv\"\n"
        "CONFIG_PARTITION_TABLE_FILENAME=\"partitions.4MB.csv\"\n"
        "# 80 MHz is the default of the chip; 160 MHz makes a program about twice as fast at a higher current (and a hotter chip)\n"
        "CONFIG_ESP8266_DEFAULT_CPU_FREQ_80=y\n"
        "# the console: 115200 baud like the ESP32 (the ROM of the chip says its first lines at 74880 baud, they look garbled at this speed)\n"
        "CONFIG_ESP_CONSOLE_UART_BAUDRATE=115200\n"
        "# -Os: the flash and the RAM are small\n"
        "CONFIG_COMPILER_OPTIMIZATION_LEVEL_RELEASE=y\n"
        "# The 80 KB of RAM: fewer sockets (a fire program with `net` needs a few), smaller TLS records (a server that sends 16 KB records does not work with them)\n"
        "CONFIG_LWIP_MAX_SOCKETS=6\n"
        "CONFIG_MBEDTLS_ASYMMETRIC_CONTENT_LEN=y\n"
        "CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN=4096\n"
        "CONFIG_MBEDTLS_SSL_OUT_CONTENT_LEN=2048\n", target->name), log, "the SDK's settings");
    nbEsp8266FullPrintf(c, project, log);
    nbWriteIfMissing(c, nbCombine(c, project, "partitions.4MB.csv"),
        "# Name,   Type, SubType, Offset,   Size,     Flags\n"
        "# The application must lie in the first MB of the flash (the chip maps 1 MB of it): 0x10000 .. 0x100000. `storage` is for a file system (SPIFFS: mount it\n"
        "# with esp_vfs_spiffs_register, then the io package reads and writes there - docs/targets/esp8266.md); the last 64 KB stay free.\n"
        "nvs,      data, nvs,     0x9000,   0x6000,\n"
        "phy_init, data, phy,     0xf000,   0x1000,\n"
        "factory,  app,  factory, 0x10000,  0xF0000,\n"
        "storage,  data, spiffs,  0x100000, 0x2F0000,\n", log, "4 MB of flash");
    nbWriteIfMissing(c, nbCombine(c, project, "partitions.2MB.csv"),
        "# Name,   Type, SubType, Offset,   Size,     Flags\n"
        "nvs,      data, nvs,     0x9000,   0x6000,\n"
        "phy_init, data, phy,     0xf000,   0x1000,\n"
        "factory,  app,  factory, 0x10000,  0xF0000,\n"
        "storage,  data, spiffs,  0x100000, 0xF0000,\n", log, "2 MB of flash");
    nbWriteIfMissing(c, nbCombine(c, project, "partitions.1MB.csv"),
        "# Name,   Type, SubType, Offset,   Size,     Flags\n"
        "# 1 MB of flash (ESP-01S, ESP-12 with a small chip): no room for a file system.\n"
        "nvs,      data, nvs,     0x9000,   0x6000,\n"
        "phy_init, data, phy,     0xf000,   0x1000,\n"
        "factory,  app,  factory, 0x10000,  0xF0000,\n", log, "1 MB of flash");
}

/* (build/pch.c: the precompiled header of the runtime for the units of a split build) */
static void nbPchApply(FcCtx* c, const NbConfig* config, const char* kind, const FgTarget* target, const char* workDir, FcList* commands, bool dryRun, bool prepare,
    FcList* planned, FcBuf* log);
static FcList* nbFirstOf(FcCtx* c, FcList* l, int n) { FcList* r = fcListNew(c); int i; for (i = 0; i < n && i < l->count; i++) fcListAdd(c, r, l->items[i]); return r; }
/* nbBuild for linkage "source": translate and build. output is the program, or the folder for a toolchain that only writes files. */
static NbResult nbBuildIn(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output) {
    NbResult r = { false, output, "", NULL };
    long long watch = nbNowMs();
    FgOptions o;
    FcLinked* linked;
    FcNatives* registry;
    FgSources program;
    FcStore store;
    FcDict* instImports = fcDictNew(c, FC_KEY_PTR);
    FcBuf log = {0};
    const char* configDirectory = config->path ? fcDirectoryName(c, config->path) : NULL;
    const char* kind;
    NbToolchain* cppToolchain;
    toolchain = nbWithDirection(c, toolchain, nbOptimizeOf(config, target));
    kind = nbKind(toolchain);
    /* (linkage static, shared, plugin: build/linkage.c) */
    if (nbBuildLinkage(c, b, config, target, toolchain, output, &r)) return r;
    /* (a quick build, `--quick`: the units forced on where the toolchain splits; its optimisation level is set below, when the compiler is known) */
    memset(&o, 0, sizeof o);
    o.target = target;
    o.mode = b->mode;
    o.intWidth = b->intWidth;
    o.floatWidth = b->floatWidth;
    o.stripping = nbStrippingOf(config);
    o.optimize = nbOptimizeOf(config, target);
    o.globalJobs = config->globalJobs ? nbGlobalJobsParse(c, config->globalJobs) + 1 : 0;   /* (GlobalJobsDefault: when the program says nothing) */
    linked = b->link ? b->link(c, b, &o, &registry, kind) : fgLinkNativeKind(c, b->path, b->prelude, b->storeRoot, b->strict, &o, &registry, kind);
    memset(&store, 0, sizeof store);
    store.root = b->storeRoot;
    if (b->overlay) b->overlay(c, b, &store);
    nbTimeLine("frontend: %lld ms", nbNowMs() - watch);
    watch = nbNowMs();
    fcMonitorStep(2, "Generating the C of the program", 0, 0);   /* (for a build that reports) */
    nbExternResources(linked, kind, target);
    program = fgGenerateSources(c, linked, registry->names, target, o.stripping, config->stats, nbQuickSplitOf(config, kind), kind, &store);
    nbTimeLine("generator: %lld ms (%d units)", nbNowMs() - watch, program.units ? program.units->count : 1);
    /* natives in C++, and the machine's compiler is C only (TinyCC): the next compiler builds it, the log says so in one line */
    if (program.natives && (cppToolchain = nbCppFallback(c, toolchain)) != NULL) {
        NbResult inner;
        nbPlanNote = nbCppFallbackNote(c, toolchain, cppToolchain, program.natives);   /* (a dry run: the plan the inner build writes has the line too) */
        inner = nbBuild(c, b, config, target, cppToolchain, output);
        nbPlanNote = NULL;
        inner.log = fcFmt(c, "%s\n%s", nbCppFallbackNote(c, toolchain, cppToolchain, program.natives), inner.log);
        return inner;
    }
    fcBufStr(&log, "");
    if (streq0(kind, "files")) {
        const char* project = NULL;
        const char* directory = nbIsEsp8266Project(target, toolchain) ? nbEsp8266Component(c, output, &project) : fcFullPath(c, ".", output);
        FcBuf more = {0};
        int i;
        nbWriteFiles(c, &store, instImports, directory, program.program, target, "fire_program.c", configDirectory, program.natives, program.units);
        /* (a split program: every unit is a source of the component) */
        fcBufStr(&more, "");
        if (program.units)
            for (i = 0; i < program.units->count; i++) {
                FgSplitUnit* u = (FgSplitUnit*)program.units->items[i];
                if (u->kind != SUK_Header && u->kind != SUK_Runtime) fcBufFmt(&more, " \"%s\"", u->name);
            }
        if (toolchain->layout && streq0(toolchain->layout, "idf-component"))
            nbWriteText(c, nbCombine(c, directory, "CMakeLists.txt"), fcFmt(c,
                "# Generated by forge for target '%s': the program as an ESP-IDF component (call %s from the application).\n"
                "idf_component_register(SRCS \"fire_program.c\"%s%s\n                       INCLUDE_DIRS \".\")\n"
                "target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:C>:-std=gnu11> $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>)\n",
                target->name, target->entryName, fcBufDone(c, &more), program.natives ? " \"fire_natives.cpp\"" : ""));
        else fcBufFree(&more);
        fcBufFmt(&log, "%s: fire_program.c%s, fire_rt.h and platform/%s/ for %s; the entry point is %s\n", directory, program.natives ? ", fire_natives.cpp" : "", target->platform, target->name, target->entryName);
        if (project) nbWriteEsp8266Project(c, project, target, &log);
        if (b->dryRun) {
            FcList* none = fcListNew(c);
            nbWritePlan(c, b->plan, toolchain, fcBufDone(c, &log), none, NULL, directory, "\x01");
            r.ok = true; r.output = project ? project : directory; r.log = "";
            return r;
        }
        if (toolchain->buildCommand && *fgTrim(c, toolchain->buildCommand)) {
            NbRunResult run = nbRunCommand(c, toolchain->buildCommand, project ? project : directory);
            r.ok = run.ok;
            nbAppendRun(&log, &run);
        } else r.ok = true;
        r.output = project ? project : directory;
        r.log = fcBufDone(c, &log);
        return r;
    }
    {
        const char* workDir = nbWorkDir(c, b, fcFullPath(c, ".", output));
        const char* cppFile;
        const char* nativesFile;
        const char* exe = fcFullPath(c, ".", output);
        NbToolchain* nativesToolchain = NULL;
        NbToolchain* provided = NULL;
        bool gui = linked->asmInfo && linked->asmInfo->gui;   /* (program.Gui: #noconsole) */
        FcList* units = NULL;
        FcList* pkgUnits = nbPackageUnits(c, &store, instImports, linked);
        FcList* unitObjects = NULL;
        FcList* unitCommands = NULL;
        FcList* sourceCommands;
        FcList* planned;
        NbResources resources;
        int sideBySide = 0, i;
        const char* cacheKey;
        const char* mapFile = NULL;
        const char* mapOptions;
        bool ok = true, compiled, built;
        if (!b->dryRun) nbMkdirs(c, fcDirectoryName(c, exe));
        cppFile = nbWriteFiles(c, &store, instImports, workDir, program.program, target, "fire_program.c", configDirectory, program.natives, program.units);
        nativesFile = program.natives ? nbCombine(c, workDir, "fire_natives.cpp") : NULL;
        if (!streq0(kind, "custom") && !nbFind(c, toolchain) && (b->dryRun || (provided = nbToolchainRequire(c, toolchain, "A native build translates the program to C and compiles it with a C toolchain.")) == NULL)) {
            /* nothing to compile with: ToolchainProvider offers one (the host asks the user: install, change, cancel - build/provider.c) */
            const char* notFound = fcFmt(c, "The compiler '%s' was not found. Install it, name another one in the toolchain of fire.native.json, or build with the toolchain 'files' and compile the sources yourself.", nbEffectiveCompiler(toolchain));
            if (b->dryRun) fcBufFmt(b->plan, "toolchain %s\nnot found %s\n", kind, nbEffectiveCompiler(toolchain));
            if (!b->keepSources) nbDeleteTree(c, workDir);
            r.output = exe; r.log = notFound; r.error = notFound;
            return r;
        }
        if (provided) { toolchain = provided; kind = nbKind(toolchain); }
        toolchain = nbWithUnitDefines(c, toolchain, pkgUnits);
        /* (a quick build: the C of the program with the level of `--quick`; the natives of the packages in units of their own keep the toolchain's optimisation) */
        if (config->quick >= 0) {
            nativesToolchain = toolchain;
            toolchain = nbQuickApply(c, toolchain, config->quick);
            fcBufFmt(&log, "%s\n", nbQuickLogLine(c, config->quick, nbKind(toolchain)));
        }
        /* (the units of packages: copied next to the program, each compiled to an object of its own before the link - with the toolchain's optimisation) */
        if (pkgUnits->count > 0) {
            /* (without warnings: the unit is the package's code, not the program's - its compiler's options otherwise) */
            NbToolchain* ut = (NbToolchain*)fcAlloc(c, sizeof *ut);
            *ut = nativesToolchain ? *nativesToolchain : *toolchain;
            ut->args = ut->args ? fcListCopy(c, ut->args) : fcListNew(c);
            fcListAdd(c, ut->args, (void*)(streq0(kind, "msvc") ? "/w" : "-w"));
            nbUnitWrapv(c, ut);
            unitObjects = fcListNew(c);
            unitCommands = fcListNew(c);
            if (nbIsWatcom(kind) || streq0(kind, "custom")) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "native-config: the package '%s' has a unit of its own (`native.units`), which the toolchain '%s' does not build.", ((NbPkgUnit*)pkgUnits->items[0])->import, kind));
            for (i = 0; i < pkgUnits->count; i++) {
                const NbPkgUnit* u = (const NbPkgUnit*)pkgUnits->items[i];
                const char* file = nbCombine(c, workDir, u->name);
                const char* obj = nbChangeExtension(c, file, streq0(kind, "msvc") ? ".obj" : ".o");
                if (!nbCopyFile(c, u->file, file)) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "native-config: the unit '%s' of the package '%s' cannot be read.", u->file, u->import));
                fcListAdd(c, unitObjects, (void*)obj);
                fcListAdd(c, unitCommands, nbCompilerCommand(c, ut, target, file, workDir, obj, false, NULL, gui, "c", true, NULL, NULL, NULL, false));
            }
        }
        /* (a split program: every unit compiled on its own, side by side - the costly ones first -, then one command links) */
        if (program.units) {
            units = fcListNew(c);
            for (i = 0; i < program.units->count; i++) if (((FgSplitUnit*)program.units->items[i])->kind != SUK_Header) fcListAdd(c, units, program.units->items[i]);
            nbUnitOrderNatives = nativesToolchain != NULL;
            nbStableSort(units, nbUnitOrderCmp);
            sourceCommands = nbSplitCommands(c, toolchain, target, units, ((FgSplitUnit*)program.units->items[0])->name, nativesFile, workDir, exe, gui, nativesToolchain, unitObjects);
            sideBySide = units->count;
        } else sourceCommands = nbBuildCommands(c, toolchain, target, cppFile, nativesFile, workDir, exe, gui, unitObjects);
        /* (`forge prepare-headers`: only the precompiled headers of the units) */
        if (b->pchOnly) {
            nbPchApply(c, config, kind, target, workDir, nbFirstOf(c, sourceCommands, sideBySide), false, true, NULL, &log);
            if (!b->keepSources) nbDeleteTree(c, workDir);
            r.ok = true; r.output = exe; r.log = fcBufDone(c, &log);
            return r;
        }
        /* (the units of packages before the link) */
        if (unitCommands) {
            NbCommand* link = (NbCommand*)sourceCommands->items[sourceCommands->count - 1];
            sourceCommands->count--;
            for (i = 0; i < unitCommands->count; i++) fcListAdd(c, sourceCommands, unitCommands->items[i]);
            fcListAdd(c, sourceCommands, link);
        }
        if (config->stats && sourceCommands->count > 0 && (mapOptions = nsMapOptions(c, nbKind(toolchain), nsMapFileOf(c, exe))) != NULL) {
            NbCommand* last = (NbCommand*)sourceCommands->items[sourceCommands->count - 1];
            NbCommand* with = (NbCommand*)fcAlloc(c, sizeof *with);
            mapFile = nsMapFileOf(c, exe);
            with->exe = last->exe; with->args = fcFmt(c, "%s %s", last->args, mapOptions);
            sourceCommands->items[sourceCommands->count - 1] = with;
        }
        /* (the Win32 resources of a project: compiled first - the key below covers what they became -, linked with the program) */
        resources = nbResourcesFor(c, b, toolchain, target, workDir, linked->asmInfo);
        nbResourcesEmbed(c, &resources, linked, toolchain, target, workDir);
        fcOut8(&log, fcBufDone(c, &resources.log));
        if (resources.objects->count > 0 && sourceCommands->count > 0) {
            NbCommand* last = (NbCommand*)sourceCommands->items[sourceCommands->count - 1];
            NbCommand* with = (NbCommand*)fcAlloc(c, sizeof *with);
            with->exe = last->exe; with->args = nbLinkArgsWithResources(c, kind, last->args, resources.objects);
            sourceCommands->items[sourceCommands->count - 1] = with;
        }
        planned = fcListNew(c);
        for (i = 0; i < resources.commands->count; i++) fcListAdd(c, planned, resources.commands->items[i]);
        for (i = 0; i < sourceCommands->count; i++) fcListAdd(c, planned, sourceCommands->items[i]);
        if (!b->dryRun && (resources.error || !nbRunResources(c, &resources, workDir, &log))) {
            if (!b->keepSources) nbDeleteTree(c, workDir);
            r.output = exe; r.log = fcBufDone(c, &log); r.error = resources.error;
            return r;
        }
        /* (the same files and commands as a program built before: that program - ProgramCache) */
        cacheKey = resources.embeds ? NULL : nbProgramCacheKey(c, toolchain, target, workDir, exe, planned, config->stats, sideBySide, config->quick);
        if (b->dryRun) {
            /* (the precompiled header of the units: planned after the key - the program does not depend on it) */
            if (sideBySide > 0) nbPchApply(c, config, kind, target, workDir, nbFirstOf(c, sourceCommands, sideBySide), true, false, planned, &log);
            nbWritePlan(c, b->plan, toolchain, fcBufDone(c, &log), planned, cacheKey, workDir, exe);
            if (!b->keepSources) nbDeleteTree(c, workDir);
            r.ok = true; r.output = exe; r.log = "";
            return r;
        }
        if (cacheKey && nbProgramCacheTryRestore(c, target, cacheKey, exe)) {
            fcMonitorStep(4, "The program is unchanged: taken from the cache", sourceCommands->count - 1, sourceCommands->count);
            fcBufFmt(&log, "The C of the program and the commands are those of a program built before: taken from the cache (%.16s).\n", cacheKey);
            sourceCommands = fcListNew(c);
        }
        compiled = sourceCommands->count > 0;
        if (sideBySide > 0 && sourceCommands->count > 0) {
            FcList* first = fcListNew(c);
            FcList* rest = fcListNew(c);
            for (i = 0; i < sourceCommands->count; i++) fcListAdd(c, i < sideBySide ? first : rest, sourceCommands->items[i]);
            nbPchApply(c, config, kind, target, workDir, first, false, false, NULL, &log);
            ok = nbCompileUnits(c, first, units, workDir, nbStatusName(c, b, exe), &log);
            if (nbObjectCacheOn()) nbObjectCacheTrim(c, target);
            sourceCommands = ok ? rest : fcListNew(c);
        }
        for (i = 0; i < sourceCommands->count; i++) {
            NbCommand* k = (NbCommand*)sourceCommands->items[i];
            NbRunResult run;
            if (sideBySide > 0) nbBuilding(4, sideBySide + 1, sideBySide + 1, nbStatusName(c, b, exe), 0, 0);
            else if (i == sourceCommands->count - 1) fcMonitorStep(4, sourceCommands->count == 1 ? "Compiling and linking the program (C)" : "Compiling the natives (C++) and linking the program", i, sourceCommands->count);
            else fcMonitorStep(3, "Compiling the program (C)", i, sourceCommands->count);
            nbLogCommand(&log, k->exe, k->args);
            run = nbRun(k->exe, k->args, workDir);
            nbTimeLine("%s: %lld ms (cpu %lld ms)", i == sourceCommands->count - 1 ? "link" : "compile", run.ms, run.cpuMs);
            nbAppendRun(&log, &run);
            if (!(ok = run.ok)) break;
        }
        built = ok && nbFileExists(exe);
        if (built && compiled && cacheKey) nbProgramCacheStore(c, target, cacheKey, exe);
        if (built && !resources.project) nbApplyPeMetadata(c, exe, linked->asmInfo, target, resources.objects->count > resources.embedded, &log);
        if (built) nbDesktopEntry(c, b, exe, linked->asmInfo, target, &log);
        if (built && config->stats) {
            /* (TinyCC writes no map: the program's C once more to an object - ELF on every host -, whose symbols have the size of each function) */
            const char* statsObj = NULL;
            if (!mapFile && streq0(kind, "tcc") && !program.units) {
                NbCommand* k = nbCompilerCommand(c, toolchain, target, cppFile, workDir, nbCombine(c, workDir, "fire_stats.o"), false, NULL, gui, "c", true, NULL, NULL, NULL, false);
                NbRunResult run;
                nbLogCommand(&log, k->exe, k->args);
                run = nbRun(k->exe, k->args, workDir);
                nbAppendRun(&log, &run);
                if (run.ok) statsObj = k->output;
            }
            nbWriteStatsFrom(c, target, exe, workDir, cppFile, mapFile, statsObj, kind, program.funcs, &log);
        }
        if (built) { const char* after = nbAfterLink(c, toolchain, target, exe); if (after) fcBufFmt(&log, "%s\n", after); }   /* (a target without an operating system: its disk image) */
        if (!b->keepSources) nbDeleteTree(c, workDir);
        r.ok = built;
        r.output = exe;
        r.log = fcBufDone(c, &log);
        if (!built) r.error = "The C++ compiler of the native build reported errors (see the build log).";
        return r;
    }
}
/* the build with the folders of its project (NbBuild.objectsDir) */
static NbResult nbBuild(FcCtx* c, const NbBuild* b, NbConfig* config, const FgTarget* target, NbToolchain* toolchain, const char* output) {
    NbResult r;
    bool brief = nbBrief;
    nbBrief = !b->dryRun && !nbVerbose();
    nbObjectsBegin(c, b->dryRun || b->pchOnly || !nbObjectCacheOn() ? NULL : b->objectsDir, b->keepSources ? NULL : b->debugDir);
    r = nbBuildIn(c, b, config, target, toolchain, output);
    if (r.ok) nbObjectsPrune(c);
    nbObjectsEnd();   /* (after an error that is thrown the next build does it) */
    nbBrief = brief;
    return r;
}
/* DefaultOutput: out, out.exe on Windows (the target's extension) */
static const char* nbDefaultOutput(FcCtx* c, const FgTarget* target) { return fcFmt(c, "out%s", target->programExtension); }
