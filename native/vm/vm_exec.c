/* fire exec [--pause-at-exit] [--report-exit] [--name <text>] [--] <program> [<arguments>] - runs another program in this console and ends with its exit code
 * (docs/spec/VM_C.md "fire exec", docs/tools/spark.md "Run and Debug").
 *
 * What an IDE needs around a console program it debugs (spark: Debug of a console program on Windows): the program runs as a child of this process with
 * its standard streams (inherited - a debugger on stdio, the Output panel see everything as before), its exit code - also 70 after "Fatal error: ..." or
 * the code of a crash of the system - is the exit code of `fire exec`. With --pause-at-exit the console window stays open at the end, as in Visual Studio:
 *
 *     <name> exited with code N.
 *     Press any key to close this window . . .
 *
 * Windows: the message goes into the console window (CONOUT$, not the redirected stdout) and any key (not a modifier alone) closes it; without a console
 * window there is nobody to press a key: no pause. The child is in a job object that ends it with this process (an IDE that kills `fire exec` ends the
 * program too); Ctrl+C reaches the program, `fire exec` waits on for its end. Before the pause the standard streams that are pipes are closed, so that
 * the one who reads them sees their end at the end of the program, not at the key.
 * --report-exit (the IDE that started it): at the end of the program, before the pause, the line "\x1E" "fire-exec-exit <code>" on stdout (after all the program wrote there) - the run is
 * over for the IDE then (its exit code, its output to the end) while the console window still waits for the key; the IDE lets `fire exec` go on alone.
 * POSIX: the message goes to stdout and a line of stdin (Enter, or the end of the input) ends the pause ("Press Enter ..."); the child ends with this
 * process on Linux (PR_SET_PDEATHSIG). The text is English (it is not part of a fire program; no culture is loaded here). */

/* the text of an exit code: a negative or an NTSTATUS-like code also in hex (Windows: 0xC0000005 is -1073741819) */
static void vmExecCodeText(char* out, size_t cap, long long code) {
    if (code < 0 || code > 0xFFFF) snprintf(out, cap, "%lld (0x%llx)", code, (unsigned long long)code & 0xFFFFFFFFull);
    else snprintf(out, cap, "%lld", code);
}

/* the message of the pause (anyKey: Windows - any key; else Enter) */
static void vmExecPauseText(char* out, size_t cap, const char* name, long long code, bool anyKey) {
    char codeText[64];
    vmExecCodeText(codeText, sizeof codeText, code);
    snprintf(out, cap, "\n%s exited with code %s.\n%s", name, codeText, anyKey ? "Press any key to close this window . . ." : "Press Enter to close this window . . .");
}

/* --report-exit: the line with the exit code of the program for the IDE (VM_EXEC_EXIT_MARK and the code) */
#define VM_EXEC_EXIT_MARK "\x1E" "fire-exec-exit "
static void vmExecReport(long long code) {
    fflush(stderr);
    fprintf(stdout, "%s%lld\n", VM_EXEC_EXIT_MARK, code);
    fflush(stdout);
}

/* the file name of a path (the name the message shows when --name is not given) */
static const char* vmExecBaseName(const char* path) {
    const char* s = strrchr(path, '/');
#if defined(_WIN32)
    const char* b = strrchr(path, '\\');
    if (b && (!s || b > s)) s = b;
#endif
    return s ? s + 1 : path;
}

#if defined(_WIN32)
typedef struct VmWText { wchar_t* p; size_t n, cap; } VmWText;
static void vmExecPut(VmWText* t, const wchar_t* s, size_t n) {
    if (t->n + n + 1 > t->cap) {
        size_t cap = t->cap ? t->cap : 256;
        while (cap < t->n + n + 1) cap *= 2;
        t->p = (wchar_t*)realloc(t->p, cap * sizeof(wchar_t));
        if (!t->p) outOfMemory();
        t->cap = cap;
    }
    memcpy(t->p + t->n, s, n * sizeof(wchar_t));
    t->n += n;
    t->p[t->n] = 0;
}
static void vmExecPutc(VmWText* t, wchar_t c, size_t times) { while (times-- > 0) vmExecPut(t, &c, 1); }
/* one argument, quoted so that the C runtime of the program splits it back (backslashes count only before a quote) */
static void vmExecQuote(VmWText* line, const char* utf8) {
    wchar_t* arg = fire_plat_toWide(utf8);
    size_t n, i;
    if (!arg) return;
    n = wcslen(arg);
    if (n > 0 && wcspbrk(arg, L" \t\n\v\"") == NULL) { vmExecPut(line, arg, n); free(arg); return; }
    vmExecPutc(line, L'"', 1);
    for (i = 0;; i++) {
        size_t slashes = 0;
        while (i < n && arg[i] == L'\\') { i++; slashes++; }
        if (i == n) { vmExecPutc(line, L'\\', slashes * 2); break; }
        if (arg[i] == L'"') { vmExecPutc(line, L'\\', slashes * 2 + 1); vmExecPutc(line, L'"', 1); }
        else { vmExecPutc(line, L'\\', slashes); vmExecPut(line, &arg[i], 1); }
    }
    vmExecPutc(line, L'"', 1);
    free(arg);
}
static BOOL WINAPI vmExecCtrl(DWORD type) { (void)type; return TRUE; }   /* (Ctrl+C is the program's: this process waits for its end; not inherited) */
static void vmExecCloseIfPipe(DWORD which) {
    HANDLE h = GetStdHandle(which);
    if (h != NULL && h != INVALID_HANDLE_VALUE && GetFileType(h) == FILE_TYPE_PIPE) { CloseHandle(h); SetStdHandle(which, NULL); }
}
/* the pause in the console window: the message, then a key that is not a modifier alone; false when there is no console window to pause in */
static bool vmExecPauseConsole(const char* text) {
    HANDLE out, in;
    wchar_t* w;
    DWORD done;
    if (GetConsoleWindow() == NULL) return false;
    out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    in = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (out == INVALID_HANDLE_VALUE || in == INVALID_HANDLE_VALUE) {
        if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
        if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
        return false;
    }
    w = fire_plat_toWide(text);
    if (w) { WriteConsoleW(out, w, (DWORD)wcslen(w), &done, NULL); free(w); }
    FlushConsoleInputBuffer(in);
    for (;;) {
        INPUT_RECORD r;
        DWORD got = 0;
        if (!ReadConsoleInputW(in, &r, 1, &got) || got == 0) break;
        if (r.EventType == KEY_EVENT && r.Event.KeyEvent.bKeyDown) {
            WORD k = r.Event.KeyEvent.wVirtualKeyCode;
            if (k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU || k == VK_LWIN || k == VK_RWIN || k == VK_CAPITAL || k == VK_NUMLOCK || k == VK_SCROLL) continue;
            break;
        }
    }
    CloseHandle(in);
    CloseHandle(out);
    return true;
}
static int vmExecRun(char** argv, int argc, bool pause, bool report, const char* name) {
    VmWText line = { NULL, 0, 0 };
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    HANDLE job;
    DWORD code = 1;
    int i;
    char text[600];
    for (i = 0; i < argc; i++) { if (i > 0) vmExecPutc(&line, L' ', 1); vmExecQuote(&line, argv[i]); }
    if (!line.p) { fputs("fire exec: which program?\n", stderr); return 2; }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    job = CreateJobObjectW(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
        memset(&info, 0, sizeof info);
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof info)) { CloseHandle(job); job = NULL; }
    }
    SetConsoleCtrlHandler(vmExecCtrl, TRUE);
    fflush(stdout); fflush(stderr);
    /* (the program shares this console and these streams: no flags of a console of its own) */
    if (!CreateProcessW(NULL, line.p, NULL, NULL, TRUE, job ? CREATE_SUSPENDED : 0, NULL, NULL, &si, &pi)) {
        char why[200];
        DWORD e = GetLastError();
        why[0] = 0;
        FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, why, sizeof why, NULL);
        fprintf(stderr, "fire exec: cannot start '%s': %s\n", argv[0], why);
        free(line.p);
        if (job) CloseHandle(job);
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? 127 : 126;
    }
    free(line.p);
    if (job) {
        if (!AssignProcessToJobObject(job, pi.hProcess)) { CloseHandle(job); job = NULL; }
        ResumeThread(pi.hThread);
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (report) vmExecReport((long long)(int)code);
    if (pause) {
        vmExecCloseIfPipe(STD_OUTPUT_HANDLE);
        vmExecCloseIfPipe(STD_ERROR_HANDLE);
        vmExecCloseIfPipe(STD_INPUT_HANDLE);
        vmExecPauseText(text, sizeof text, name ? name : vmExecBaseName(argv[0]), (long long)(int)code, true);
        vmExecPauseConsole(text);
    }
    if (job) CloseHandle(job);
    return (int)code;
}
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif
static int vmExecRun(char** argv, int argc, bool pause, bool report, const char* name) {
    pid_t pid, self = getpid();
    int status = 0, code;
    struct sigaction ignore, oldInt, oldQuit;
    char text[600];
    char** args = (char**)malloc(sizeof(char*) * (size_t)(argc + 1));
    if (!args) outOfMemory();
    memcpy(args, argv, sizeof(char*) * (size_t)argc);
    args[argc] = NULL;
    fflush(stdout); fflush(stderr);
    /* (Ctrl+C is the program's: this process waits for its end, as system() does) */
    memset(&ignore, 0, sizeof ignore);
    ignore.sa_handler = SIG_IGN;
    sigemptyset(&ignore.sa_mask);
    sigaction(SIGINT, &ignore, &oldInt);
    sigaction(SIGQUIT, &ignore, &oldQuit);
    pid = fork();
    if (pid == 0) {
        sigaction(SIGINT, &oldInt, NULL);
        sigaction(SIGQUIT, &oldQuit, NULL);
#if defined(__linux__)
        prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0);   /* (ends with `fire exec`, as the job object on Windows) */
        if (getppid() != self) _exit(137);
#endif
        execvp(args[0], args);
        fprintf(stderr, "fire exec: cannot start '%s': %s\n", args[0], strerror(errno));
        _exit(errno == ENOENT ? 127 : 126);
    }
    free(args);
    (void)self;
    if (pid < 0) { fprintf(stderr, "fire exec: cannot start '%s': %s\n", argv[0], strerror(errno)); return 126; }
    while (waitpid(pid, &status, 0) < 0) { if (errno != EINTR) { status = 1 << 8; break; } }
    sigaction(SIGINT, &oldInt, NULL);
    sigaction(SIGQUIT, &oldQuit, NULL);
    code = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
    if (report) vmExecReport(code);
    if (pause) {
        int c;
        vmExecPauseText(text, sizeof text, name ? name : vmExecBaseName(argv[0]), code, false);
        fputs(text, stdout);
        fputc('\n', stdout);
        fflush(stdout);
        while ((c = getchar()) != EOF && c != '\n') { }
    }
    return code;
}
#else
static int vmExecRun(char** argv, int argc, bool pause, bool report, const char* name) {
    (void)argv; (void)argc; (void)pause; (void)report; (void)name;
    fputs("fire exec: this system cannot start processes\n", stderr);
    return 2;
}
#endif

/* fire exec ... at argv[2...]: the exit code of the program (2 for a wrong command line, 126/127 when it cannot be started) */
static int vmExec(int argc, char** argv) {
    bool pause = false, report = false;
    const char* name = NULL;
    int i = 2;
    for (; i < argc; i++) {
        if (strcmp(argv[i], "--pause-at-exit") == 0) pause = true;
        else if (strcmp(argv[i], "--report-exit") == 0) report = true;
        else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) name = argv[++i];
        else if (strcmp(argv[i], "--") == 0) { i++; break; }
        else if (argv[i][0] == '-' && argv[i][1] != 0) { fprintf(stderr, "fire exec: unknown option '%s' (fire help)\n", argv[i]); return 2; }
        else break;
    }
    if (i >= argc) { fputs("fire exec: which program? (fire exec [--pause-at-exit] [--report-exit] [--name <text>] [--] <program> [<arguments>])\n", stderr); return 2; }
    return vmExecRun(argv + i, argc - i, pause, report, name);
}
