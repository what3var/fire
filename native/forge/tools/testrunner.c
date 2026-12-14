/* native/forge/tools/testrunner.c - `forge test` (Phase D 4, commit b833e71b): src/fire.Compiler/TestRunner.cs (TestProtocol, RunInVm, RunNative, Driver,
 * WriteSummary) and CommandLine.Test of CommandLine.cs. The tests run as a program: in the VM - the VM in C, `fire run <program.fbc>` (the C# forge runs
 * them in its own VM in the process; the VM in C prints the same) - or with --engine native as a native program for this machine (NativeBuilder.Build into
 * a folder fire-test-<guid> of the temp folder). Both report through the lines of the driver (tools/testdriver.c) on stdout.
 *
 * Where the VM is: FIRE_VM_EXE, else `fire` (`fire-i32`, ...) next to forge-c - as CVm.Locate finds it; building it into the cache when there is none
 * is CVm's (the engine vm of Phase D 3) and not here. The libraries of the program's packages and of a project's own natives (the overlay of the store) are
 * built as for the engine vm and found by the VM through FIRE_PKG_PATH (PackageImports.RegisterForRun). The command line is CommandLineParser.Parse
 * (tools/commands.c): several files (as files: the Linker with their paths), -D, -f, -i, --types. Not ported: the spinner of a console (`[\\] ...`
 * while a test runs, only in a terminal - the output of the VM is read when it has ended); cancelling is TestRunner.Cancel, spark's, not the command
 * line's. */

typedef enum TrStatus { TR_PASSED, TR_FAILED, TR_ERROR } TrStatus;
typedef struct TrResult { const char* cls; const char* method; const char* name; const char* description; TrStatus status; const char* message; bool finished; FcBuf output;
                         const char* file; int line; /* where the test is: its file (a full path; NULL: not known) and the line of its method */ } TrResult;
typedef struct TrRun { const char* title; FcList* results; FcList* problems; double seconds; } TrRun;
typedef struct TrProtocol { FcCtx* c; TrRun* run; TrResult* current; bool done; const char* base; /* the folder the files of the driver are relative to */
                            FcList* paths; /* without a plan: the files of the command line (the driver names them by their names) */ } TrProtocol;

static int trCount(const TrRun* r, TrStatus s) { int i, n = 0; for (i = 0; i < r->results->count; i++) if (((const TrResult*)r->results->items[i])->status == s) n++; return n; }
static bool trOk(const TrRun* r) { return trCount(r, TR_FAILED) == 0 && trCount(r, TR_ERROR) == 0 && r->problems->count == 0; }

/* the fields of a line of the driver (Split('|')), with "\n" for the escaped line breaks */
static const char* trUnescape(FcCtx* c, const char* s) { return fgReplace(c, s, "\\n", "\n"); }
static const char* trPart(FcCtx* c, FcList* parts, int i) { return i < parts->count ? trUnescape(c, (const char*)parts->items[i]) : ""; }
static const char* trRest(FcCtx* c, FcList* parts, int from) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = from; i < parts->count; i++) { if (i > from) fcBufChar(&b, '|'); fcBufStr(&b, (const char*)parts->items[i]); }
    return trUnescape(c, fcBufDone(c, &b));
}
/* a line of a stack trace `   at <fn> (<where>)` (OutputLocations.AnyFrame): its function and what stands in the brackets; false: not a frame */
static bool trFrame(FcCtx* c, const char* line, const char** fn, const char** where) {
    const char* p = line;
    const char* open;
    size_t n = strlen(line);
    while (*p == ' ' || *p == '\t') p++;
    if (p == line || strncmp(p, "at ", 3) != 0) return false;
    p += 3;
    while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\t')) n--;
    if (n == 0 || line[n - 1] != ')') return false;
    for (open = line + n - 1; open > p && *open != '('; open--) { }
    if (open <= p + 1 || open[-1] != ' ' || memchr(open + 1, '(', (size_t)(line + n - 1 - (open + 1))) || memchr(open + 1, ')', (size_t)(line + n - 1 - (open + 1)))) return false;
    *fn = fcFmt(c, "%.*s", (int)(open - 1 - p), p);
    *where = fcFmt(c, "%.*s", (int)(line + n - 1 - (open + 1)), open + 1);
    return true;
}
/* OutputLocations.WithoutTestDriver and TestProtocol.WithTrace: the message of a failed test with its trace up to the test (without the frames of Testing.Assert
 * and of the driver) */
static const char* trWithTrace(FcCtx* c, const char* text) {
    const char* at = strstr(text, "\n   at ");
    FcList* lines;
    FcBuf b = {0};
    const char* s;
    const char *fn, *where;
    int i, first = 0, cut;
    if (!at) return text;
    lines = fcListNew(c);
    for (s = at + 1; ; ) {
        const char* e = strchr(s, '\n');
        fcListAdd(c, lines, (void*)fcFmt(c, "%.*s", (int)(e ? e - s : (long)strlen(s)), s));
        if (!e) break;
        s = e + 1;
    }
    if (lines->count > 0 && !*(const char*)lines->items[lines->count - 1]) lines->count--;
    while (first < lines->count && trFrame(c, (const char*)lines->items[first], &fn, &where)
        && (strncmp(fn, "Assert.", 7) == 0 || strncmp(fn, "Testing.", 8) == 0 || strcmp(fn, "Assertion.construct") == 0)) first++;
    for (cut = first; cut < lines->count; cut++)
        if (trFrame(c, (const char*)lines->items[cut], &fn, &where) && (strncmp(fn, "__Tests.", 8) == 0 || (strcmp(where, "prelude") == 0 && strcmp(fn, "<main>") == 0))) break;
    fcBufStr(&b, fcFmt(c, "%.*s", (int)(at - text), text));
    for (i = first; i < cut; i++) { fcBufChar(&b, '\n'); fcBufStr(&b, (const char*)lines->items[i]); }
    return fcBufDone(c, &b);
}
/* `forge test --report json` (M3: spark's test explorer): one JSON object per line on stdout, as the run goes - `run` (a run begins: its title), `start` (a test
 * begins), `result` (a test is over: status passed|failed|error, message, what it printed), `problem` (not a test: an attribute, a test object that could not
 * be made, a program that stopped), `error` (the run could not be compiled: the errors as forge prints them), `done` (the run is over: seconds and counts),
 * `end` (all is over: ok, the exit code). Without it: the summary as text. */
static bool trReport;
static const char* trReportRun;   /* the title of the run that is going */
static void trEmitBegin(FcBuf* b, const char* type) { fcBufStr(b, "{\"type\":"); fcEsc(b, type); if (trReportRun) { fcBufStr(b, ",\"run\":"); fcEsc(b, trReportRun); } }
static void trEmitStr(FcBuf* b, const char* key, const char* value) { fcBufFmt(b, ",\"%s\":", key); fcEsc(b, value ? value : ""); }
static void trEmitEnd(FcBuf* b) { fcBufStr(b, "}\n"); fwrite(b->p, 1, b->len, stdout); fflush(stdout); fcBufFree(b); }
static void trEmitResult(const TrResult* r, bool started) {
    FcBuf b = {0};
    fcBufStr(&b, "");
    trEmitBegin(&b, started ? "start" : "result");
    trEmitStr(&b, "class", r->cls); trEmitStr(&b, "method", r->method); trEmitStr(&b, "name", r->name); trEmitStr(&b, "description", r->description);
    if (r->file) { trEmitStr(&b, "file", r->file); fcBufFmt(&b, ",\"line\":%d", r->line); }   /* (additive: where the test is, F1 of ROADMAP_IDE) */
    if (!started) {
        trEmitStr(&b, "status", r->status == TR_PASSED ? "passed" : r->status == TR_FAILED ? "failed" : "error");
        trEmitStr(&b, "message", r->message);
        trEmitStr(&b, "output", r->output.p ? r->output.p : "");
    }
    trEmitEnd(&b);
}
static void trEmitText(const char* type, const char* text) {
    FcBuf b = {0};
    fcBufStr(&b, "");
    trEmitBegin(&b, type);
    trEmitStr(&b, "text", text);
    trEmitEnd(&b);
}
/* a message of a run that could not be compiled (or another error): the error output, with --report json an event `error` */
static void trErrorText(const char* text) {
    size_t n = strlen(text);
    if (!trReport) { fputs(text, stderr); return; }
    while (n > 0 && (text[n - 1] == '\n' || text[n - 1] == '\r')) n--;
    { FcCtx t; fcCtxInit(&t); trEmitText("error", fcStrN(&t, text, n)); fcCtxFree(&t); }
}

static void trClose(TrProtocol* p) {
    if (!p->current) return;
    if (!p->current->finished && !p->current->message[0]) p->current->message = "the test did not finish";
    if (trReport) trEmitResult(p->current, false);
    p->current = NULL;
}
/* TestProtocol.Line */
static void trLine(TrProtocol* p, const char* line) {
    FcCtx* c = p->c;
    FcList* parts;
    const char* kind;
    if (!fcStartsWith(line, TD_MARKER)) {
        if (p->current) { fcBufStr(&p->current->output, line); fcBufChar(&p->current->output, '\n'); }
        return;
    }
    parts = fgSplit(c, line + strlen(TD_MARKER), '|');
    kind = (const char*)parts->items[0];
    if (strcmp(kind, "S") == 0) {
        TrResult* r = (TrResult*)fcAlloc(c, sizeof *r);
        trClose(p);
        memset(r, 0, sizeof *r);
        r->cls = trPart(c, parts, 1); r->method = trPart(c, parts, 2); r->name = fcFmt(c, "%s.%s", trPart(c, parts, 1), trPart(c, parts, 3)); r->description = trPart(c, parts, 4);
        if (parts->count > 6 && trPart(c, parts, 5)[0] && strcmp(trPart(c, parts, 5), "?") != 0) {
            const char* file = trPart(c, parts, 5);
            int k;
            if (!p->base && p->paths)
                for (k = 0; k < p->paths->count; k++)
                    if (strcmp(fcBaseName((const char*)p->paths->items[k]), file) == 0) { file = (const char*)p->paths->items[k]; break; }
            r->file = fcFullPath(c, p->base ? p->base : ".", file);
            r->line = atoi(trPart(c, parts, 6));
        }
        r->status = TR_ERROR; r->message = "";
        fcBufStr(&r->output, "");
        fcListAdd(c, p->run->results, r);
        p->current = r;
        if (trReport) trEmitResult(r, true);
    } else if (strcmp(kind, "P") == 0) {
        if (p->current) { p->current->status = TR_PASSED; p->current->finished = true; }
    } else if (strcmp(kind, "F") == 0 || strcmp(kind, "E") == 0) {
        if (p->current) { p->current->status = kind[0] == 'F' ? TR_FAILED : TR_ERROR; p->current->message = trWithTrace(c, trRest(c, parts, 1)); p->current->finished = true; }
    } else if (strcmp(kind, "C") == 0) {
        if (p->current && p->current->status != TR_ERROR) {
            p->current->message = fcFmt(c, "%s[CleanTest] threw: %s", p->current->status == TR_FAILED ? fcFmt(c, "%s; ", p->current->message) : "", trRest(c, parts, 1));
            p->current->status = TR_ERROR;
        }
    } else if (strcmp(kind, "X") == 0) {
        trClose(p);
        if (strcmp(trPart(c, parts, 2), "construct") == 0)
            fcListAdd(c, p->run->problems, (void*)fcFmt(c, "%s: the test object could not be made (new %s()): %s", trPart(c, parts, 1), trPart(c, parts, 1), trRest(c, parts, 3)));
        else fcListAdd(c, p->run->problems, (void*)fcFmt(c, "%s: [%s] threw: %s", trPart(c, parts, 1), trPart(c, parts, 2), trRest(c, parts, 3)));
    } else if (strcmp(kind, "D") == 0) {
        trClose(p);
        p->done = true;
    }
}
/* TestProtocol.Stopped: the program stopped - the running test is an error with this message */
static void trStopped(TrProtocol* p, const char* message) {
    if (p->current && !p->current->finished) { p->current->status = TR_ERROR; p->current->message = message; p->current->finished = true; trClose(p); }
    else fcListAdd(p->c, p->run->problems, (void*)fcFmt(p->c, "The test run stopped: %s", message));
}

/* the lines of a text (StreamReader.ReadLine: \n, \r\n, \r) to the protocol */
static void trLines(TrProtocol* p, const char* text, size_t n) {
    size_t i = 0, start = 0;
    while (i < n) {
        if (text[i] == '\n' || text[i] == '\r') {
            trLine(p, fcStrN(p->c, text + start, i - start));
            if (text[i] == '\r' && i + 1 < n && text[i + 1] == '\n') i++;
            start = ++i;
        } else i++;
    }
    if (start < n) trLine(p, fcStrN(p->c, text + start, n - start));
}

/* the protocol that reads the output of the program while it runs (--report json: the events come live); NULL: it is read when the program has ended */
static TrProtocol* trLive;
static FcBuf trLivePending;
static void trLiveFeed(const char* data, size_t n) {
    size_t i, start = 0;
    if (!trLive) return;
    for (i = 0; i < n; i++) {
        if (data[i] == '\n') {
            size_t len;
            fcBufPut(&trLivePending, data + start, i - start);
            len = trLivePending.len;
            if (len > 0 && trLivePending.p[len - 1] == '\r') len--;
            trLine(trLive, fcStrN(trLive->c, len ? trLivePending.p : "", len));
            trLivePending.len = 0;
            start = i + 1;
        }
    }
    if (start < n) fcBufPut(&trLivePending, data + start, n - start);
}
static void trLiveFlush(void) {
    if (trLive && trLivePending.len > 0) trLine(trLive, fcStrN(trLive->c, trLivePending.p, trLivePending.len));
    trLivePending.len = 0;
}

/* a program with its arguments: what it writes to stdout and stderr, its exit code (Process.ExitCode: 128 + the signal when one ended it) */
static const char* trPkgPath;   /* FIRE_PKG_PATH of the program that runs (NULL: as it is) */
/* FIRE_FORGE / FIRE_VM of the program that runs, unless they are set: this forge and the VM `fire` next to it - a test that starts forge or the VM
 * (spark.services, ui.host's HostView) finds them, also a native test program, which has neither next to it (trLocateTools) */
static char trForge[4096], trVm[4096];
static void trLocateTools(const char* argv0) {
    char* slash;
    trForge[0] = trVm[0] = 0;
#ifdef _WIN32
    if (!fwSelfPath(trForge, sizeof trForge)) trForge[0] = 0;
    (void)argv0;
#else
    {
        ssize_t n = readlink("/proc/self/exe", trForge, sizeof trForge - 1);
        if (n > 0) trForge[n] = 0;
        else if (!argv0 || !realpath(argv0, trForge)) trForge[0] = 0;
    }
#endif
    if (!trForge[0] || !nbFileExists(trForge)) { trForge[0] = 0; return; }
    snprintf(trVm, sizeof trVm, "%s", trForge);
    slash = strrchr(trVm, '/');
#ifdef _WIN32
    { char* bs = strrchr(trVm, '\\'); if (bs && (!slash || bs > slash)) slash = bs; }
#endif
    if (!slash) { trVm[0] = 0; return; }
#ifdef _WIN32
    snprintf(slash + 1, sizeof trVm - (size_t)(slash + 1 - trVm), "fire.exe");
#else
    snprintf(slash + 1, sizeof trVm - (size_t)(slash + 1 - trVm), "fire");
#endif
    if (!nbFileExists(trVm)) trVm[0] = 0;
}
#ifdef _WIN32
static int trExec(FcCtx* c, char** argv, FcBuf* out, FcBuf* err) {
    char* env[4] = { NULL, NULL, NULL, NULL };
    int code, ne = 0;
    fflush(stdout);
    fflush(stderr);
    if (trPkgPath && *trPkgPath) env[ne++] = (char*)fcFmt(c, "FIRE_PKG_PATH=%s", trPkgPath);
    if (trForge[0] && !(getenv("FIRE_FORGE") && *getenv("FIRE_FORGE"))) env[ne++] = (char*)fcFmt(c, "FIRE_FORGE=%s", trForge);
    if (trVm[0] && !(getenv("FIRE_VM") && *getenv("FIRE_VM"))) env[ne++] = (char*)fcFmt(c, "FIRE_VM=%s", trVm);
    code = fwRun(argv[0], fwCommandLineOf(c, argv), NULL, (const char* const*)env, out, err);
    return code;
}
#else
static int trExec(FcCtx* c, char** argv, FcBuf* out, FcBuf* err) {
    int o[2], e[2], status = 0;
    pid_t pid;
    struct pollfd fds[2];
    if (pipe(o) != 0 || pipe(e) != 0) return -1;
    fflush(stdout);
    fflush(stderr);
    pid = fork();
    if (pid == 0) {
        signal(SIGPIPE, SIG_DFL);   /* (forge ignores SIGPIPE: the child gets the default) */
        dup2(o[1], 1); dup2(e[1], 2);
        close(o[0]); close(o[1]); close(e[0]); close(e[1]);
        if (trPkgPath && *trPkgPath) setenv("FIRE_PKG_PATH", trPkgPath, 1);
        if (trForge[0] && !(getenv("FIRE_FORGE") && *getenv("FIRE_FORGE"))) setenv("FIRE_FORGE", trForge, 1);
        if (trVm[0] && !(getenv("FIRE_VM") && *getenv("FIRE_VM"))) setenv("FIRE_VM", trVm, 1);
        execv(argv[0], argv);
        _exit(127);
    }
    close(o[1]); close(e[1]);
    fds[0].fd = o[0]; fds[0].events = POLLIN;
    fds[1].fd = e[0]; fds[1].events = POLLIN;
    while (fds[0].fd >= 0 || fds[1].fd >= 0) {
        int k;
        if (poll(fds, 2, -1) < 0) { if (errno == EINTR) continue; break; }
        for (k = 0; k < 2; k++) {
            char buf[65536];
            ssize_t n;
            if (fds[k].fd < 0 || !(fds[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            n = read(fds[k].fd, buf, sizeof buf);
            if (n > 0) { fcBufPut(k == 0 ? out : err, buf, (size_t)n); if (k == 0) trLiveFeed(buf, (size_t)n); }
            else { close(fds[k].fd); fds[k].fd = -1; }
        }
    }
    (void)c;
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
}
#endif

/* ---- the driver of a run ---- */
typedef struct TrDriver { TrRun* run; PjPlan* plan; FcList* files; int tests; const TdFilter* filter; } TrDriver;
typedef struct TrDriverCall { TrDriver* d; int first; } TrDriverCall;
/* Driver.FileOf: the path of the source relative to the project (a plan), else the name of the file */
static const char* trFileOfSource(FcCtx* c, void* state, int source) {
    TrDriverCall* call = (TrDriverCall*)state;
    TrDriver* d = call->d;
    int i = source - call->first;
    if (d->plan) {
        if (i < 0 || i >= d->plan->sources->count) return NULL;
        return fgReplace(c, pjRelative(c, d->plan->project->project->directory, ((const PjSource*)d->plan->sources->items[i])->path), "\\", "/");
    }
    return d->files && i >= 0 && i < d->files->count ? (const char*)d->files->items[i] : NULL;
}
static const char* trDriverText(FcCtx* c, void* state, FcList* program, int firstUserSource) {
    TrDriverCall call;
    call.d = (TrDriver*)state;
    call.first = firstUserSource;
    return tdGenerate(c, program, firstUserSource, trFileOfSource, &call, call.d->run->problems, &call.d->tests, call.d->filter);
}

static double trNow(void) { struct timeval tv; gettimeofday(&tv, NULL); return (double)tv.tv_sec + tv.tv_usec / 1e6; }

typedef struct TrArgs {
    const char* file; const char* projectName; const char* engine; const char* filter; const char* toolchainName; const char* configFile;
    const char* linkage;    /* --linkage (NULL: the project's, as `forge build` takes it) */
    int mode; bool keepAll;
    bool debugInfo;         /* --debug-info: the native tests built for the debugger (with -m DEBUG and FIRE_DEBUG: Test Explorer > Debug of spark) */
    FcList* files;          /* the files of the command line (several: their texts, Phase D 4) */
    FcList* defines;        /* -D */
    int floatWidth, intWidth, types;   /* -f, -i (0: none), --types (-1: none) */
    NbConfig* (*config)(FcCtx* c, const struct TrArgs* a);   /* the configuration of --engine native with the switches of the command line (KeepAll) */
    const void* options;    /* (the TcOptions of tools/commands.c) */
    bool report;            /* --report json */
    bool overlays;          /* --overlay: the texts of files from other files (an editor's unsaved text) */
    void (*planHook)(FcCtx* c, const void* options, PjPlan* plan);   /* the overlays into the plan of a project */
} TrArgs;
/* (tools/commands.c) a plan of texts without a project: the files with the defines and the type checking of the command line */
static PjPlan* tcTestFilesPlan(FcCtx* c, FcList* paths, FcList* defines, int types);
static const char* tcPkgPath(FcCtx* c, FcList* libraries);   /* (tools/commands.c) the folders of the libraries for FIRE_PKG_PATH */
/* the defines and the type checking of the command line in a project's plan */
static void trPlanOptions(FcCtx* c, const TrArgs* a, PjPlan* plan) {
    PjSettings* s;
    int i;
    if ((!a->defines || a->defines->count == 0) && a->types < 0) return;
    s = (PjSettings*)fcAlloc(c, sizeof *s);
    *s = *plan->settings;
    s->defines = s->defines ? fcListCopy(c, s->defines) : fcListNew(c);
    for (i = 0; a->defines && i < a->defines->count; i++) fcListAdd(c, s->defines, a->defines->items[i]);
    if (a->types >= 0) s->typeChecking = a->types == 1 ? "strict" : "lax";
    plan->settings = s;
}
/* the files need the link of a plan (several, or what the link of one file does not take) */
static bool trPlanWanted(const TrArgs* a) { return (a->files && a->files->count > 1) || (a->defines && a->defines->count > 0) || a->floatWidth || a->intWidth || a->types >= 0 || a->overlays; }

/* the VM for the widths of a program (CVm.Locate: FIRE_VM_EXE, next to forge-c, in the cache, or built into it now - build/cvm.c; the C# forge runs the
 * tests in its own VM) */
static const char* trLocateVm(FcCtx* c, int intWidth, int floatWidth) {
    const char* error = NULL;
    const char* vm = nvLocate(c, intWidth, floatWidth, NULL, &error);
    if (!vm) fcThrow(c, FC_ERR_INTERNAL, 0, 0, NULL, fcFmt(c, "vm: %s", error));
    return vm;
}

/* a unique folder in the temp folder (Path.GetTempPath() + prefix + Guid) */
static const char* trTempFolder(FcCtx* c, const char* prefix) {
    unsigned char g[16];
    FILE* f = fopen("/dev/urandom", "rb");
    char hex[33];
    int i;
    const char* dir;
    if (!f || fread(g, 1, 16, f) != 16) { for (i = 0; i < 16; i++) g[i] = (unsigned char)(rand() & 0xFF); }
    if (f) fclose(f);
    for (i = 0; i < 16; i++) snprintf(hex + 2 * i, 3, "%02x", g[i]);
    dir = fcFmt(c, "%s%s%s", nbTempPath(c), prefix, hex);
    nbMkdirs(c, dir);
    return dir;
}
static void trRemoveTree(const char* path) {
    DIR* d = opendir(path);
    struct dirent* e;
    if (d) {
        while ((e = readdir(d)) != NULL) {
            char sub[4096];
            struct stat st;
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
            snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
            if (lstat(sub, &st) == 0 && S_ISDIR(st.st_mode)) trRemoveTree(sub); else unlink(sub);
        }
        closedir(d);
    }
    rmdir(path);
}

/* the warnings of a step (the DiagnosticCollector of the command line: each as it is reported) */
static void trWarnings(FcCtx* step, FILE* err) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 0; i < step->diags->count; i++) {
        FcDiagnostic* d = (FcDiagnostic*)step->diags->items[i];
        if (d->severity != FC_SEV_WARNING) continue;
        fcDiagLogLine(&b, d);
    }
    fwrite(b.p, 1, b.len, err);
    fcBufFree(&b);
    step->diags->count = 0;
}

/* RunInVm: the tests of the file or the plan, in the VM in C */
static TrRun* trRunInVm(FcCtx* c, const char* title, const TrArgs* a, PjPlan* plan, FcList* files, const TdFilter* filter, const char* prelude, const char* storeRoot) {
    TrRun* run = (TrRun*)fcAlloc(c, sizeof *run);
    TrProtocol p;
    TrDriver d;
    FcLinked* linked;
    double start = trNow();
    run->title = title; run->results = fcListNew(c); run->problems = fcListNew(c);
    memset(&p, 0, sizeof p); p.c = c; p.run = run; p.base = plan ? plan->project->project->directory : NULL; p.paths = a->files;
    memset(&d, 0, sizeof d); d.run = run; d.plan = plan; d.files = files; d.filter = filter;
    c->testDriver = trDriverText;
    c->testDriverState = &d;
    trPkgPath = NULL;
    if (!plan && trPlanWanted(a)) { plan = tcTestFilesPlan(c, a->files, a->defines, a->types); d.plan = NULL; }
    if (plan) {
        PjLinkIn in;
        FcStore* store = NULL;
        FcNatives* registry = NULL;
        memset(&in, 0, sizeof in);
        in.plan = plan; in.prelude = prelude; in.storeRoot = storeRoot; in.modeOverride = a->mode; in.floatWidthOverride = a->floatWidth; in.intWidthOverride = a->intWidth;
        in.storeOut = &store;
        linked = pjLink(c, &in, &registry);
        c->testDriver = NULL;
        if (d.tests > 0) {
            /* (the libraries of its packages and of the project's own natives, for the VM: PackageImports.RegisterForRun) */
            nvStoreRoot = storeRoot;
            trPkgPath = tcPkgPath(c, nvEnsureLibraries(c, linked, store, registry, NULL));
        }
    } else linked = fcLinkFile(c, a->file, prelude, storeRoot, fcStrictTag(a->file), a->mode);
    c->testDriver = NULL;
    if (d.tests > 0) {
        FcBuf fbc = {0}, out = {0}, err = {0};
        const char* vm = trLocateVm(c, linked->intWidth, linked->floatWidth);
        const char* dir = trTempFolder(c, "fire-test-");
        const char* file = fcFmt(c, "%s/tests.fbc", dir);
        char* argv[4];
        FILE* f;
        int code;
        fcProgramFileWrite(c, linked, true, &fbc);
        f = fopen(file, "wb");
        if (f) { fwrite(fbc.p, 1, fbc.len, f); fclose(f); }
        fcBufFree(&fbc);
        argv[0] = (char*)vm; argv[1] = (char*)"run"; argv[2] = (char*)file; argv[3] = NULL;
        fcBufStr(&out, ""); fcBufStr(&err, "");
#ifndef _WIN32
        if (trReport) trLive = &p;
#endif
        code = trExec(c, argv, &out, &err);
        trPkgPath = NULL;
        trRemoveTree(dir);
        if (trLive) { trLiveFlush(); trLive = NULL; } else trLines(&p, out.p, out.len);
        if (!p.done) {
            /* (the VM in C reports an exception nobody caught as UncaughtScriptException does: "Unhandled exception of type 'X': message") */
            const char* unhandled = strstr(err.p, "Unhandled exception of type ");
            if (unhandled && code != 0) {
                const char* end = strchr(unhandled, '\n');
                trStopped(&p, end ? fcStrN(c, unhandled, (size_t)(end - unhandled)) : fcStr(c, unhandled));
            } else trStopped(&p, "the program ended before the tests were done (`leave`/`terminate`?)");
        }
        fcBufFree(&out); fcBufFree(&err);
    }
    run->seconds = trNow() - start;
    return run;
}

/* RunNative: the tests as a native program for this machine */
static TrRun* trRunNative(FcCtx* c, const char* title, const TrArgs* a, PjPlan* plan, FcList* files, const TdFilter* filter, const char* prelude, const char* storeRoot, NbConfig* config) {
    TrRun* run = (TrRun*)fcAlloc(c, sizeof *run);
    TrProtocol p;
    TrDriver d;
    double start = trNow();
    const FgTarget* target;
    NbToolchain* toolchain;
    const char* dir;
    const char* exe;
    NbBuild b;
    NbResult r;
    run->title = title; run->results = fcListNew(c); run->problems = fcListNew(c);
    memset(&p, 0, sizeof p); p.c = c; p.run = run; p.base = plan ? plan->project->project->directory : NULL; p.paths = a->files;
    memset(&d, 0, sizeof d); d.run = run; d.plan = plan; d.files = files; d.filter = filter;
    target = nbResolveTarget(c, config, NULL);
    toolchain = nbResolveToolchain(c, config, target, a->toolchainName, NB_PURPOSE_BUILD);
    if (a->debugInfo) toolchain = pjDebugToolchain(c, toolchain);   /* (without optimisation, with debug information: the program runs under the debugger) */
    dir = trTempFolder(c, "fire-test-");
    exe = fcFmt(c, "%s/tests", dir);
    memset(&b, 0, sizeof b);
    b.path = a->file; b.prelude = prelude; b.storeRoot = storeRoot; b.strict = plan ? false : fcStrictTag(a->file); b.mode = a->mode;
    b.floatWidth = a->floatWidth; b.intWidth = a->intWidth;
    if (!plan && trPlanWanted(a)) { b.link = pjNbLink; b.project = tcTestFilesPlan(c, a->files, a->defines, a->types); }
    /* (the linkage of the project, as `forge build` takes it - a program of linkage "shared" is a host for plugins, and so are its tests: what they
     * build with `--host <the test program>` loads into them; a plugin's own tests are an ordinary program) */
    if (plan && !a->linkage && plan->settings->linkage && !fcAsciiIEq(plan->settings->linkage, "plugin")) {
        NbConfig* own = (NbConfig*)fcAlloc(c, sizeof *own);
        *own = *config;
        own->linkage = plan->settings->linkage;
        config = own;
    }
    /* (the C++ natives of the project and its libraries: in the store of the generator, ProjectNativeOverlay) */
    if (plan) { pjApplyBuildSettings(c, config, plan); b.link = pjNbLink; b.overlay = pjNbOverlay; b.project = plan; }
    c->testDriver = trDriverText;
    c->testDriverState = &d;
    FC_TRY(c) {
        r = nbBuild(c, &b, config, target, toolchain, exe);
    } FC_CATCH(c) {
        c->testDriver = NULL;
        trRemoveTree(dir);
        fcRethrow(c);
    } FC_END_TRY;
    c->testDriver = NULL;
    if (!r.ok) {
        const char* log = r.log;
        size_t n = strlen(log);
        while (n > 0 && (log[n - 1] == '\n' || log[n - 1] == '\r' || log[n - 1] == ' ' || log[n - 1] == '\t')) n--;
        fcListAdd(c, run->problems, (void*)fcFmt(c, "The native build of the tests failed:\n%.*s", (int)n, log));
    } else if (d.tests > 0) {
        FcBuf out = {0}, err = {0};
        char* argv[2];
        int code;
        argv[0] = (char*)exe; argv[1] = NULL;
        fcBufStr(&out, ""); fcBufStr(&err, "");
        code = trExec(c, argv, &out, &err);
        trLines(&p, out.p, out.len);
        if (!p.done) {
            /* (the lines of stderr as ErrorDataReceived collects them: AppendLine each, then Trim) */
            const char* text = pjTrim(c, err.p);
            trStopped(&p, fcFmt(c, "the program ended with code %d before the tests were done%s%s", code, *text ? ": " : "", text));
        }
        fcBufFree(&out); fcBufFree(&err);
    }
    trRemoveTree(dir);
    run->seconds = trNow() - start;
    return run;
}

/* WriteSummary: the list of the tests and the sums */
static void trWriteSummary(FcCtx* c, const TrRun* run, FcBuf* o) {
    int i, k, passed = trCount(run, TR_PASSED), failed = trCount(run, TR_FAILED), errors = trCount(run, TR_ERROR);
    fcBufFmt(o, "Tests of %s:\n", run->title);
    for (i = 0; i < run->results->count; i++) {
        const TrResult* r = (const TrResult*)run->results->items[i];
        FcList* lines;
        fcBufFmt(o, "%s  %s\n", r->status == TR_PASSED ? "  ok    " : r->status == TR_FAILED ? "  FAILED" : "  ERROR ", r->name);
        if (r->status == TR_PASSED) continue;
        if (r->description[0]) fcBufFmt(o, "          (%s)\n", r->description);
        lines = fgSplit(c, r->message, '\n');
        for (k = 0; k < lines->count; k++) fcBufFmt(o, "          %s\n", (const char*)lines->items[k]);
        if (r->output.len > 0) {
            /* (TrimEnd: the white space of .NET at the end) */
            const char* text = fcStrN(c, r->output.p, r->output.len);
            size_t n = r->output.len;
            while (n > 0 && (text[n - 1] == ' ' || (text[n - 1] >= 0x09 && text[n - 1] <= 0x0D))) n--;
            fcBufStr(o, "          output:\n");
            lines = fgSplit(c, fcStrN(c, text, n), '\n');
            for (k = 0; k < lines->count; k++) {
                const char* line = (const char*)lines->items[k];
                size_t m = strlen(line);
                while (m > 0 && line[m - 1] == '\r') m--;
                fcBufFmt(o, "            %.*s\n", (int)m, line);
            }
        }
    }
    for (i = 0; i < run->problems->count; i++) {
        FcList* lines = fgSplit(c, (const char*)run->problems->items[i], '\n');
        for (k = 0; k < lines->count; k++) {
            const char* line = (const char*)lines->items[k];
            size_t m = strlen(line);
            while (m > 0 && line[m - 1] == '\r') m--;
            fcBufFmt(o, k == 0 ? "  PROBLEM %.*s\n" : "          %.*s\n", (int)m, line);
        }
    }
    if (run->results->count == 0 && run->problems->count == 0) fcBufStr(o, "  no tests (a test is a method with [Test], see docs/tools/testing.md)\n");
    fcBufFmt(o, "%d test%s: %d passed, %d failed, %d error%s", run->results->count, run->results->count == 1 ? "" : "s", passed, failed, errors, errors == 1 ? "" : "s");
    if (run->problems->count > 0) fcBufFmt(o, ", %d problem%s", run->problems->count, run->problems->count == 1 ? "" : "s");
    fcBufFmt(o, " (%.2f s)\n", run->seconds);
}

/* ---- CommandLine.Test ---- */
static bool trIsProjectFile(const char* path) { return fcEndsWith(path, ".fireproj") || fcEndsWith(path, ".firesln") || fcEndsWith(path, ".FIREPROJ") || fcEndsWith(path, ".FIRESLN"); }

/* the one solution, else the one project of the current folder (Directory.GetFiles: NULL and the count when there is not exactly one) */
static const char* trFindHere(FcCtx* c, const char* extension, int* count) {
    DIR* d = opendir(".");
    struct dirent* e;
    const char* found = NULL;
    *count = 0;
    if (!d) return NULL;
    while ((e = readdir(d)) != NULL) {
        size_t n = strlen(e->d_name), m = strlen(extension);
        if (n >= m && fcAsciiIEq(e->d_name + n - m, extension) && nbFileExists(e->d_name)) { (*count)++; found = fcFullPath(c, ".", e->d_name); }
    }
    closedir(d);
    return *count == 1 ? found : NULL;
}

/* the line of a compile error of a run (DescribeErrors, after the title) */
static void trDescribe(FcCtx* step, const char* title) {
    FcList* diags = fcDiagnosticsOf(step, &step->err, NULL);
    FcBuf b = {0};
    int i;
    fcBufFmt(&b, "%s: ", title);
    for (i = 0; i < diags->count; i++) {
        FcDiagnostic* d = (FcDiagnostic*)diags->items[i];
        fcDiagLogLine(&b, d);
    }
    if (diags->count == 0) fcBufChar(&b, '\n');
    trErrorText(b.p);
    fcBufFree(&b);
}
/* --report json: the end of all runs */
static void trReportEnd(bool ok, int code) {
    FcBuf b = {0};
    if (!trReport) return;
    trReportRun = NULL;
    fcBufStr(&b, "");
    trEmitBegin(&b, "end");
    fcBufFmt(&b, ",\"ok\":%s,\"exitCode\":%d", ok ? "true" : "false", code);
    trEmitEnd(&b);
}
/* --report json: a run begins, a run is over (its problems, its counts) */
static void trReportBegin(const char* title) {
    FcBuf b = {0};
    if (!trReport) return;
    trReportRun = NULL;
    fcBufStr(&b, "");
    trEmitBegin(&b, "run");
    trEmitStr(&b, "title", title);
    trEmitEnd(&b);
    trReportRun = title;
}
static void trReportDone(const TrRun* run) {
    FcBuf b = {0};
    int i;
    if (!trReport) return;
    for (i = 0; i < run->problems->count; i++) trEmitText("problem", (const char*)run->problems->items[i]);
    fcBufStr(&b, "");
    trEmitBegin(&b, "done");
    fcBufFmt(&b, ",\"seconds\":%.3f,\"passed\":%d,\"failed\":%d,\"errors\":%d", run->seconds, trCount(run, TR_PASSED), trCount(run, TR_FAILED), trCount(run, TR_ERROR));
    trEmitEnd(&b);
}

/* `forge-c test [<file>... | <project.fireproj> | <solution.firesln>] [-p <project>] [--engine vm|native] [-m <mode>] [--filter A.B,C] [-D name] [-f 32|64] [-i 16|32|64]`
 * (the options parsed by CommandLineParser.Parse, tools/commands.c) */
static int trTestRun(TrArgs* args, const char* prelude, const char* storeRoot) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    TrArgs a = *args;
    FcList* runs;
    FcBuf out = {0};
    const TdFilter* filter;
    NbConfig* volatile config = NULL;
    const char* engine;
    volatile bool compileFailed = false;
    volatile int i;
    fcCtxInit(c);
    trLocateTools(NULL);
    /* the tests of a program with a window: a crash shows no message (docs/spec/STACKTRACE.md section 15) - the processes of the run inherit it */
    if (!getenv("FIRE_CRASH_DIALOG")) setenv("FIRE_CRASH_DIALOG", "0", 1);
    if (!a.files) a.files = fcListNew(c);
    if (a.files->count > 0) a.file = (const char*)a.files->items[0];
    if (!a.file) {
        /* nothing named: the solution in this folder, else the project */
        int n;
        const char* found = trFindHere(c, ".firesln", &n);
        if (n == 0) found = trFindHere(c, ".fireproj", &n);
        if (!found) { fprintf(stderr, n == 0 ? "No file was named and there is no solution or project in this folder.\n" : "There are several solutions or projects in this folder: name one.\n"); fcCtxFree(c); return 2; }
        a.file = found;
        fcListAdd(c, a.files, (void*)found);
    }
    for (i = 0; i < a.files->count; i++) if (!nbFileExists((const char*)a.files->items[i])) { fprintf(stderr, "File not found: %s\n", (const char*)a.files->items[i]); fcCtxFree(c); return 2; }
    filter = a.filter ? tdFilterParse(c, a.filter) : NULL;
    trReport = a.report;
    trReportRun = NULL;
    engine = a.engine ? a.engine : "vm";
    runs = fcListNew(c);
    fcBufStr(&out, "");
    if (strcmp(engine, "native") == 0) {
        FC_TRY(c) {
            config = a.config(c, &a);
        } FC_CATCH(c) {
            const char* m = c->err.message ? c->err.message : "";
            fprintf(stderr, "%s\n", fcStartsWith(m, "native-config: ") ? m + 15 : m);
            fcCtxFree(c);
            return 2;
        } FC_END_TRY;
    }
#define TR_GUARDED(title, call) do { \
        FcCtx step; \
        fcCtxInit(&step); step.collecting = true; \
        trReportBegin(title); \
        FC_TRY(&step) { TrRun* run_ = (call); trWarnings(&step, stderr); fcListAdd(c, runs, run_); trReportDone(run_); } \
        FC_CATCH(&step) { \
            trWarnings(&step, stderr); \
            if (step.err.kind == FC_ERR_NATIVE) { trErrorText(fcFmt(&step, "%s: error E7001: Not supported by the native backend yet: %s\n", (title), step.err.message)); compileFailed = true; } \
            else if (pjIsCompileErrorKind(step.err.kind) || step.err.kind == FC_ERR_PROJECT) { trDescribe(&step, (title)); compileFailed = true; } \
            else if (step.err.kind == FC_ERR_INTERNAL && step.err.message && fcStartsWith(step.err.message, "native-config: ")) { trErrorText(fcFmt(&step, "%s\n", step.err.message + 15)); compileFailed = true; } \
            else { const char* m_ = step.err.message ? step.err.message : "internal error"; trErrorText(fcFmt(&step, "%s\n", fcStartsWith(m_, "vm: ") ? m_ + 4 : m_)); trReportEnd(false, 1); fcCtxFree(&step); fcCtxFree(c); return 1; } \
        } FC_END_TRY; \
        /* (the runs live in the context of their step: it is freed with the command) */ \
    } while (0)
    if (a.files->count == 1 && trIsProjectFile(a.file)) {
        PjWorkspace* volatile w = NULL;
        FcList* volatile projects = NULL;
        FC_TRY(c) {
            w = pjWorkspaceOpen(c, a.file);
            projects = fcListNew(c);
            if (a.projectName) fcListAdd(c, projects, pjSelectProject(w, a.projectName));
            else for (i = 0; i < w->members->count; i++) fcListAdd(c, projects, w->members->items[i]);
        } FC_CATCH(c) {
            fprintf(stderr, "%s\n", c->err.message ? c->err.message : "");
            fcCtxFree(c);
            return 2;
        } FC_END_TRY;
        for (i = 0; i < projects->count; i++) {
            PjLoaded* project = (PjLoaded*)projects->items[i];
            PjPlan* plan = pjPlanCreate(w, project, true);
            if (plan->errors->count > 0) { trReportBegin(project->project->name); trErrorText(fcFmt(c, "%s: %s\n", project->project->name, fgJoin(c, plan->errors, "\n"))); compileFailed = true; continue; }
            trPlanOptions(c, &a, plan);
            if (a.planHook) a.planHook(c, a.options, plan);
            if (strcmp(engine, "native") == 0) TR_GUARDED(project->project->name, trRunNative(&step, project->project->name, &a, plan, NULL, filter, prelude, storeRoot, config));
            else TR_GUARDED(project->project->name, trRunInVm(&step, project->project->name, &a, plan, NULL, filter, prelude, storeRoot));
        }
    } else {
        FcList* names = fcListNew(c);
        const char* title;
        for (i = 0; i < a.files->count; i++) fcListAdd(c, names, (void*)fcBaseName((const char*)a.files->items[i]));
        title = fgJoin(c, names, ", ");
        if (strcmp(engine, "native") == 0) TR_GUARDED(title, trRunNative(&step, title, &a, NULL, names, filter, prelude, storeRoot, config));
        else TR_GUARDED(title, trRunInVm(&step, title, &a, NULL, names, filter, prelude, storeRoot));
    }
#undef TR_GUARDED
    {
        int all = 0, passed = 0, failed = 0, errors = 0;
        bool ok = !compileFailed;
        for (i = 0; i < runs->count; i++) {
            const TrRun* run = (const TrRun*)runs->items[i];
            all += run->results->count; passed += trCount(run, TR_PASSED); failed += trCount(run, TR_FAILED); errors += trCount(run, TR_ERROR);
            if (!trOk(run)) ok = false;
            if (runs->count > 1 && run->results->count == 0 && run->problems->count == 0) continue;   /* a project of the solution without tests */
            trWriteSummary(c, run, &out);
            fcBufChar(&out, '\n');
        }
        if (runs->count > 1) fcBufFmt(&out, "All: %d tests, %d passed, %d failed, %d errors\n", all, passed, failed, errors);
        if (trReport) { fcBufFree(&out); trReportEnd(ok, ok ? 0 : 1); fcCtxFree(c); return ok ? 0 : 1; }
        {
            FcBuf utf8 = {0};
            fcBufStr(&utf8, "");
            fcOut8(&utf8, out.p);
            fwrite(utf8.p, 1, utf8.len, stdout);
            fcBufFree(&utf8);
        }
        fcBufFree(&out);
        fcCtxFree(c);
        return ok ? 0 : 1;
    }
}
