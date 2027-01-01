/* fire exec [--pause-at-exit] [--report <base>] [--name <text>] [--cwd <folder>] [--env NAME=VALUE]... [--] <program> [<arguments>] - runs another
 * program in this console and ends with its exit code (docs/spec/VM_C.md "fire exec", docs/tools/spark.md "Run and Debug").
 *
 * What an IDE needs around a console program that runs in a console window of its own (spark: Run and Debug of a console program): the program runs
 * as a child of this process in this console - its input and output are the console's, so the `console` package works - and its exit code (also 70
 * after "Fatal error: ..." or the code of a crash of the system) is the exit code of `fire exec`. With --pause-at-exit the window stays open at the end,
 * as in Visual Studio:
 *
 *     <name> exited with code N.
 *     Press any key to close this window . . .
 *
 * --report <base> (the IDE that started it - a side channel, the console is the program's):
 *   <base>.pid    "<pid of fire exec> <pid of the program>" once the program runs (CPU and memory of both for the IDE)
 *   <base>.err    a copy of what the program writes to stderr (it still appears in the console): the IDE reads "Fatal error: ..." from it
 *   <base>.exit   the exit code when the program has ended (126/127 when it could not be started) - before the pause: the run is over for the IDE
 *                 while the window still waits for the key
 * (each written to <file>.tmp first and then renamed: who sees the file sees it whole). --cwd and --env (a terminal emulator that does not pass on the
 * folder or the environment of the IDE): the folder and variables of the program.
 *
 * Windows: the message goes into the console window (CONOUT$) and any key (not a modifier alone) closes it; without a console window nobody could press
 * a key: no pause. The child is in a job object that ends it with this process (an IDE that kills `fire exec` ends the program too); Ctrl+C reaches the
 * program, `fire exec` waits for its end. POSIX: on a terminal any key (raw mode), else a line of stdin (Enter, or the end of the input); the child ends
 * with this process on Linux (PR_SET_PDEATHSIG). The text is English (it is not part of a fire program; no culture is loaded here). */

/* the text of an exit code: a negative or an NTSTATUS-like code also in hex (Windows: 0xC0000005 is -1073741819) */
static void vmExecCodeText(char* out, size_t cap, long long code) {
    if (code < 0 || code > 0xFFFF) snprintf(out, cap, "%lld (0x%llx)", code, (unsigned long long)code & 0xFFFFFFFFull);
    else snprintf(out, cap, "%lld", code);
}

/* the message of the pause (anyKey: any key; else Enter) */
static void vmExecPauseText(char* out, size_t cap, const char* name, long long code, bool anyKey) {
    char codeText[64];
    vmExecCodeText(codeText, sizeof codeText, code);
    snprintf(out, cap, "\n%s exited with code %s.\n%s", name, codeText, anyKey ? "Press any key to close this window . . ." : "Press Enter to close this window . . .");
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

/* ---- --report <base>: the side channel ---- */
static const char* g_vmExecReport = NULL;
static FILE* g_vmExecErr = NULL;

/* <base><ext> with `text`, whole: written to .tmp and renamed */
static void vmExecReportFile(const char* ext, const char* text) {
    char path[4200], tmp[4300];
    FILE* f;
    if (!g_vmExecReport) return;
    snprintf(path, sizeof path, "%s%s", g_vmExecReport, ext);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (!(f = vmFopen(tmp, "wb"))) return;
    fputs(text, f);
    fclose(f);
#if defined(_WIN32)
    vmReplaceFile(tmp, path);
#else
    rename(tmp, path);
#endif
}
static void vmExecReportPids(long long self, long long child) {
    char text[64];
    snprintf(text, sizeof text, "%lld %lld\n", self, child);
    vmExecReportFile(".pid", text);
}
static void vmExecReportExit(long long code) {
    char text[32];
    snprintf(text, sizeof text, "%lld\n", code);
    if (g_vmExecErr) { fclose(g_vmExecErr); g_vmExecErr = NULL; }
    vmExecReportFile(".exit", text);
}
static void vmExecOpenErr(void) {
    char path[4200];
    if (!g_vmExecReport) return;
    snprintf(path, sizeof path, "%s.err", g_vmExecReport);
    g_vmExecErr = vmFopen(path, "wb");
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

/* what the program wrote to stderr: into the .err file and on to this process's stderr - a console gets the UTF-8 as UTF-16 (an incomplete sequence at
 * the end of a piece waits for the next one) */
static char g_vmExecCarry[4];
static int g_vmExecCarried = 0;
static void vmExecErrOut(const char* data, DWORD n) {
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    DWORD mode, done;
    char buf[4100];
    DWORD len = 0, keep = 0, i;
    if (g_vmExecErr) { fwrite(data, 1, n, g_vmExecErr); fflush(g_vmExecErr); }
    if (h == NULL || h == INVALID_HANDLE_VALUE) return;
    if (!GetConsoleMode(h, &mode)) { WriteFile(h, data, n, &done, NULL); return; }
    memcpy(buf, g_vmExecCarry, (size_t)g_vmExecCarried);
    len = (DWORD)g_vmExecCarried;
    memcpy(buf + len, data, n);
    len += n;
    /* the last bytes that start a sequence not yet complete */
    for (i = 1; i <= 3 && i <= len; i++) {
        unsigned char c = (unsigned char)buf[len - i];
        if ((c & 0xC0) == 0x80) continue;
        if ((c >= 0xC0 && i < 2) || (c >= 0xE0 && i < 3) || (c >= 0xF0 && i < 4)) keep = i;
        break;
    }
    g_vmExecCarried = (int)keep;
    memcpy(g_vmExecCarry, buf + len - keep, keep);
    len -= keep;
    if (len > 0) {
        int wn = MultiByteToWideChar(CP_UTF8, 0, buf, (int)len, NULL, 0);
        wchar_t* w = wn > 0 ? (wchar_t*)malloc(sizeof(wchar_t) * (size_t)wn) : NULL;
        if (w) {
            MultiByteToWideChar(CP_UTF8, 0, buf, (int)len, w, wn);
            WriteConsoleW(h, w, (DWORD)wn, &done, NULL);
            free(w);
        }
    }
}
static void vmExecDrain(HANDLE pipe) {
    char buf[4096];
    DWORD avail = 0, got = 0;
    while (pipe && PeekNamedPipe(pipe, NULL, 0, NULL, &avail, NULL) && avail > 0) {
        if (!ReadFile(pipe, buf, avail < sizeof buf ? avail : (DWORD)sizeof buf, &got, NULL) || got == 0) break;
        vmExecErrOut(buf, got);
    }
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
static void vmExecInheritable(DWORD which) {
    HANDLE h = GetStdHandle(which);
    if (h != NULL && h != INVALID_HANDLE_VALUE) SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
}
static int vmExecRun(char** argv, int argc, bool pause, const char* name, const char* cwd) {
    VmWText line = { NULL, 0, 0 };
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    HANDLE job, errRead = NULL, errWrite = NULL;
    DWORD code = 1;
    wchar_t* dir = NULL;
    int i, result;
    char text[600];
    for (i = 0; i < argc; i++) { if (i > 0) vmExecPutc(&line, L' ', 1); vmExecQuote(&line, argv[i]); }
    if (!line.p) { fputs("fire exec: which program?\n", stderr); return 2; }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (g_vmExecReport) {
        /* (stderr through a pipe of this process - the console and the .err file; stdin and stdout stay the console's, named) */
        SECURITY_ATTRIBUTES sa;
        sa.nLength = sizeof sa; sa.lpSecurityDescriptor = NULL; sa.bInheritHandle = TRUE;
        if (CreatePipe(&errRead, &errWrite, &sa, 0)) {
            SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
            vmExecInheritable(STD_INPUT_HANDLE);
            vmExecInheritable(STD_OUTPUT_HANDLE);
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
            si.hStdError = errWrite;
        } else errRead = errWrite = NULL;
        vmExecOpenErr();
    }
    job = CreateJobObjectW(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
        memset(&info, 0, sizeof info);
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof info)) { CloseHandle(job); job = NULL; }
    }
    SetConsoleCtrlHandler(vmExecCtrl, TRUE);
    fflush(stdout); fflush(stderr);
    if (cwd) dir = fire_plat_toWide(cwd);
    /* (the program shares this console: no flags of a console of its own) */
    if (!CreateProcessW(NULL, line.p, NULL, NULL, TRUE, job ? CREATE_SUSPENDED : 0, NULL, dir, &si, &pi)) {
        char why[200];
        DWORD e = GetLastError();
        why[0] = 0;
        FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, why, sizeof why, NULL);
        fprintf(stderr, "fire exec: cannot start '%s': %s\n", argv[0], why);
        if (g_vmExecErr) fprintf(g_vmExecErr, "fire exec: cannot start '%s': %s\n", argv[0], why);
        free(line.p); free(dir);
        if (job) CloseHandle(job);
        if (errRead) { CloseHandle(errRead); CloseHandle(errWrite); }
        result = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? 127 : 126;
        vmExecReportExit(result);
        if (pause) { vmExecPauseText(text, sizeof text, name ? name : vmExecBaseName(argv[0]), result, true); vmExecPauseConsole(text); }
        return result;
    }
    free(line.p); free(dir);
    if (errWrite) CloseHandle(errWrite);   /* (the program's end of the pipe: its end comes with the program) */
    if (job) {
        if (!AssignProcessToJobObject(job, pi.hProcess)) { CloseHandle(job); job = NULL; }
        ResumeThread(pi.hThread);
    }
    vmExecReportPids((long long)GetCurrentProcessId(), (long long)pi.dwProcessId);
    for (;;) {
        vmExecDrain(errRead);
        if (WaitForSingleObject(pi.hProcess, errRead ? 20 : INFINITE) == WAIT_OBJECT_0) break;
    }
    vmExecDrain(errRead);
    if (errRead) CloseHandle(errRead);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    vmExecReportExit((long long)(int)code);
    if (pause) {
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
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif
static void vmExecDrain(int fd) {
    char buf[4096];
    ssize_t got;
    if (fd < 0) return;
    while ((got = read(fd, buf, sizeof buf)) > 0) {
        ssize_t w = write(2, buf, (size_t)got);
        (void)w;
        if (g_vmExecErr) { fwrite(buf, 1, (size_t)got, g_vmExecErr); fflush(g_vmExecErr); }
    }
}
/* the pause: on a terminal any key (raw mode), else a line (or the end) of stdin */
static void vmExecPause(const char* name, long long code) {
    char text[600];
    struct termios old, raw;
    bool tty = isatty(0) && tcgetattr(0, &old) == 0;
    int c;
    vmExecPauseText(text, sizeof text, name, code, tty);
    fputs(text, stdout);
    fputc(tty ? ' ' : '\n', stdout);
    fflush(stdout);
    if (tty) {
        char k;
        ssize_t got;
        raw = old;
        raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        tcflush(0, TCIFLUSH);
        tcsetattr(0, TCSANOW, &raw);
        got = read(0, &k, 1);
        (void)got;
        tcsetattr(0, TCSANOW, &old);
        fputc('\n', stdout);
        return;
    }
    while ((c = getchar()) != EOF && c != '\n') { }
}
static int vmExecRun(char** argv, int argc, bool pause, const char* name, const char* cwd) {
    pid_t pid, self = getpid();
    int status = 0, code, errPipe[2] = { -1, -1 }, report[2] = { -1, -1 };
    struct sigaction ignore, oldInt, oldQuit;
    char** args = (char**)malloc(sizeof(char*) * (size_t)(argc + 1));
    if (!args) outOfMemory();
    memcpy(args, argv, sizeof(char*) * (size_t)argc);
    args[argc] = NULL;
    if (g_vmExecReport) {
        if (pipe(errPipe) != 0) errPipe[0] = errPipe[1] = -1;
        vmExecOpenErr();
    }
    if (pipe(report) == 0) { fcntl(report[0], F_SETFD, FD_CLOEXEC); fcntl(report[1], F_SETFD, FD_CLOEXEC); }   /* (errno of exec) */
    fflush(stdout); fflush(stderr);
    /* (Ctrl+C is the program's: this process waits for its end, as system() does) */
    memset(&ignore, 0, sizeof ignore);
    ignore.sa_handler = SIG_IGN;
    sigemptyset(&ignore.sa_mask);
    sigaction(SIGINT, &ignore, &oldInt);
    sigaction(SIGQUIT, &ignore, &oldQuit);
    pid = fork();
    if (pid == 0) {
        int e;
        ssize_t w;
        sigaction(SIGINT, &oldInt, NULL);
        sigaction(SIGQUIT, &oldQuit, NULL);
        ignore.sa_handler = SIG_DFL;
        sigaction(SIGPIPE, &ignore, NULL);   /* (the VM ignores SIGPIPE - fire_guardInit -, the program it starts gets the default) */
#if defined(__linux__)
        prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0);   /* (ends with `fire exec`, as the job object on Windows) */
        if (getppid() != self) _exit(137);
#endif
        if (errPipe[1] >= 0) { dup2(errPipe[1], 2); close(errPipe[1]); close(errPipe[0]); }
        if (cwd && chdir(cwd) != 0) { e = errno; w = write(report[1], &e, sizeof e); (void)w; _exit(126); }
        execvp(args[0], args);
        e = errno;
        w = write(report[1], &e, sizeof e);
        (void)w;
        _exit(e == ENOENT ? 127 : 126);
    }
    free(args);
    if (errPipe[1] >= 0) { close(errPipe[1]); fcntl(errPipe[0], F_SETFL, fcntl(errPipe[0], F_GETFL) | O_NONBLOCK); }
    if (report[1] >= 0) close(report[1]);
    if (pid < 0) {
        fprintf(stderr, "fire exec: cannot start '%s': %s\n", argv[0], strerror(errno));
        code = 126;
    } else {
        int e = 0;
        if (report[0] >= 0 && read(report[0], &e, sizeof e) == (ssize_t)sizeof e) {
            fprintf(stderr, "fire exec: cannot start '%s': %s\n", argv[0], strerror(e));
            if (g_vmExecErr) fprintf(g_vmExecErr, "fire exec: cannot start '%s': %s\n", argv[0], strerror(e));
        } else vmExecReportPids((long long)self, (long long)pid);
        for (;;) {
            pid_t r;
            if (errPipe[0] >= 0) {
                struct pollfd p;
                p.fd = errPipe[0]; p.events = POLLIN; p.revents = 0;
                poll(&p, 1, 20);
                vmExecDrain(errPipe[0]);
            }
            r = waitpid(pid, &status, errPipe[0] >= 0 ? WNOHANG : 0);
            if (r == pid) break;
            if (r < 0 && errno != EINTR) { status = 1 << 8; break; }
        }
        vmExecDrain(errPipe[0]);
        code = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
    }
    if (errPipe[0] >= 0) close(errPipe[0]);
    if (report[0] >= 0) close(report[0]);
    sigaction(SIGINT, &oldInt, NULL);
    sigaction(SIGQUIT, &oldQuit, NULL);
    vmExecReportExit(code);
    if (pause) vmExecPause(name ? name : vmExecBaseName(argv[0]), code);
    return code;
}
#else
static int vmExecRun(char** argv, int argc, bool pause, const char* name, const char* cwd) {
    (void)argv; (void)argc; (void)pause; (void)name; (void)cwd;
    fputs("fire exec: this system cannot start processes\n", stderr);
    return 2;
}
#endif

/* fire exec ... at argv[2...]: the exit code of the program (2 for a wrong command line, 126/127 when it cannot be started) */
static int vmExec(int argc, char** argv) {
    bool pause = false;
    const char* name = NULL;
    const char* cwd = NULL;
    int i = 2;
    for (; i < argc; i++) {
        if (strcmp(argv[i], "--pause-at-exit") == 0) pause = true;
        else if (strcmp(argv[i], "--report") == 0 && i + 1 < argc) g_vmExecReport = argv[++i];
        else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) name = argv[++i];
        else if (strcmp(argv[i], "--cwd") == 0 && i + 1 < argc) cwd = argv[++i];
        else if (strcmp(argv[i], "--env") == 0 && i + 1 < argc) {
            char nameBuf[256];
            const char* pair = argv[++i];
            const char* eq = strchr(pair, '=');
            if (!eq || eq == pair || (size_t)(eq - pair) >= sizeof nameBuf) { fprintf(stderr, "fire exec: --env needs NAME=VALUE, not '%s'\n", pair); return 2; }
            snprintf(nameBuf, sizeof nameBuf, "%.*s", (int)(eq - pair), pair);
            vmSetEnv(nameBuf, eq + 1);
        }
        else if (strcmp(argv[i], "--") == 0) { i++; break; }
        else if (argv[i][0] == '-' && argv[i][1] != 0) { fprintf(stderr, "fire exec: unknown option '%s' (fire help)\n", argv[i]); return 2; }
        else break;
    }
    if (i >= argc) { fputs("fire exec: which program? (fire exec [--pause-at-exit] [--report <base>] [--name <text>] [--cwd <folder>] [--env NAME=VALUE] [--] <program> [<arguments>])\n", stderr); return 2; }
    return vmExecRun(argv + i, argc - i, pause, name, cwd);
}
