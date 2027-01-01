/* fire native bridge "process" (C): the natives behind `#import "process"` (docs/stdlib/process.md) - starting programs, their standard input, output and error as pipes,
 * waiting for them, their exit code, ending them. The fire side (Process, ProcessOptions, ProcessResult, ProcessStream - fire source) is the same in the VM and in a
 * native build; this file is what its `__Proc...` functions do.
 *
 * This file is the one implementation, in C99 ("language": "c"): the native build puts it into the generated program, the virtual machine runs it in a shared
 * library built from it (native/abi/fire_pkg_abi.h) - a C compiler such as TinyCC is enough. POSIX: fork + execvp (an error of exec comes back through a pipe),
 * pipes that do not block; Windows: CreateProcessW with anonymous pipes (PIPE_NOWAIT on the end of the program), a command line quoted by the rules of the C runtime
 * and a Unicode environment block. Where there are no processes (FreeRTOS, ESP32, the browser) every function reports NotSupported.
 *
 * Nothing here waits: reading what is not there yet gives -3, a full input pipe takes what fits (the fire code waits with Sleep between the attempts, so a program
 * that waits for a process does not hold the library and the other fire threads keep running). A process is an integer handle in a table of this bridge. Every
 * function reports an error the same way: a result of -1/false/undefined and the code and message of this thread (`__ProcLastError`, `__ProcLastErrorMessage`, in
 * the bridge error slot of the runtime), from which the fire code throws a ProcessException. The calls are serialised (the lock of the library in the VM, the
 * one lock of the fire threads in a native program): the table needs no lock of its own.
 *
 * Elevated processes (Process.RunElevated/StartElevated, see "elevated" below): pkexec, sudo -A and osascript are started like any other process with
 * the words built here (never a shell line of the arguments' text); Windows asks UAC with ShellExecuteExW "runas" and keeps the handle of the process. */
#ifndef FIRE_BRIDGE_PROCESS_H
#define FIRE_BRIDGE_PROCESS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define FIRE_PROC_WIN32 1
#include <shellapi.h>
#elif (defined(__unix__) || defined(__APPLE__)) && !defined(__EMSCRIPTEN__) && !defined(FIRE_PLATFORM_FREERTOS_H) && !defined(ESP_PLATFORM)
#define FIRE_PROC_POSIX 1
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
/* (glibc declares it only with _XOPEN_SOURCE; undeclared, its result would be an int and lose half of the address) */
extern char* realpath(const char* path, char* resolved);
extern char** environ;
#endif

enum { FIRE_PROC_NONE = 0, FIRE_PROC_INVALID_ARGUMENT = 1, FIRE_PROC_INVALID_HANDLE = 2, FIRE_PROC_FILE_NOT_FOUND = 3, FIRE_PROC_PERMISSION = 4,
       FIRE_PROC_NOT_SUPPORTED = 5, FIRE_PROC_OTHER = 6, FIRE_PROC_NOT_EXITED = 7, FIRE_PROC_DIRECTORY_NOT_FOUND = 8 };
enum { FIRE_PROC_REDIRECT_INPUT = 1, FIRE_PROC_REDIRECT_OUTPUT = 2, FIRE_PROC_REDIRECT_ERROR = 4, FIRE_PROC_MERGE_ERROR = 8 };
/* the window of the process (Process.WindowMode; Windows only - POSIX processes have no window): HIDDEN no console window (CREATE_NO_WINDOW) and SW_HIDE
 * for a program with a window; NEW_CONSOLE a console window of its own (CREATE_NEW_CONSOLE); HIDDEN_WITHOUT_CONSOLE: CREATE_NO_WINDOW when this program has
 * no console window (every stream is redirected - an empty console window would only pop up), else it shares this program's console. (16 is
 * FIRE_PROC_ELEVATED_EXITCODE below.) */
enum { FIRE_PROC_HIDDEN = 32, FIRE_PROC_NEW_CONSOLE = 64, FIRE_PROC_HIDDEN_WITHOUT_CONSOLE = 128 };
#define FIRE_PROC_WOULD_BLOCK (-3)

static int64_t fire_proc_fail(int code, const char* message) {
    g_ioError.code = code;
    snprintf(g_ioError.message, sizeof g_ioError.message, "%s", message);
    return -1;
}
static int64_t fire_proc_fail2(int code, const char* a, const char* b, const char* c) {
    g_ioError.code = code;
    snprintf(g_ioError.message, sizeof g_ioError.message, "%s%s%s", a, b, c);
    return -1;
}
static void fire_proc_ok(void) { g_ioError.code = 0; g_ioError.message[0] = 0; }

/* ---- text: a fire string as UTF-8 (malloc; the caller frees it) ---------------------------------------------------------------------------- */
static char* fire_proc_utf8(Value v) {
    FireLen n = v.kind == K_String ? strOf(v)->length : 0;
    char* out = (char*)malloc(blockSize(5, n, 3));   /* (strToUtf8 keeps room for a whole sequence) */
    if (out == NULL) allocFailed();
    strToUtf8(v, out, blockSize(5, n, 3));
    return out;
}

/* the strings of an array as UTF-8 (a NULL-terminated array of malloc'd strings); `ok` false when an element is not a string */
static char** fire_proc_strings(Value array, uint32_t* count, int* ok) {
    char** out;
    uint32_t i;
    *count = 0;
    *ok = 1;
    if (array.kind != K_Array) { *ok = array.kind == K_Undefined; return NULL; }
    if (arrOf(array)->length > 0x7FFFFFFF) allocFailed();
    out = (char**)calloc((size_t)arrOf(array)->length + 1, sizeof(char*));
    if (out == NULL) { *ok = 0; return NULL; }
    for (i = 0; i < arrOf(array)->length; i++) {
        Value item = arrItems(arrOf(array))[i];
        if (item.kind != K_String) { *ok = 0; break; }
        out[i] = fire_proc_utf8(item);
    }
    *count = i;
    return out;
}
static void fire_proc_freeStrings(char** s) {
    size_t i;
    if (s == NULL) return;
    for (i = 0; s[i] != NULL; i++) free(s[i]);
    free(s);
}

/* ---- the table of the processes ------------------------------------------------------------------------------------------------------------- */
typedef struct FireProc {
#if defined(FIRE_PROC_POSIX)
    pid_t pid;
    int in, out, err;
#elif defined(FIRE_PROC_WIN32)
    HANDLE process;
    DWORD pid;
    HANDLE in, out, err;
#endif
    int exited;
    int64_t code;
    char* report;   /* ProcessOptions.Owned: the file of what it started (Own; malloc'd, removed with the handle) */
} FireProc;

static FireProc** g_procTable = NULL;
static size_t g_procCount = 0, g_procCap = 0;
#if defined(FIRE_PROC_POSIX)
static pid_t* g_procOrphans = NULL;   /* closed before they ended: reaped later (no zombies) */
static size_t g_procOrphanCount = 0, g_procOrphanCap = 0;
static void fire_proc_reapOrphans(void) {
    size_t i = 0;
    while (i < g_procOrphanCount) {
        int status;
        pid_t r = waitpid(g_procOrphans[i], &status, WNOHANG);
        if (r == g_procOrphans[i] || (r < 0 && errno == ECHILD)) g_procOrphans[i] = g_procOrphans[--g_procOrphanCount];
        else i++;
    }
}
static void fire_proc_addOrphan(pid_t pid) {
    if (g_procOrphanCount == g_procOrphanCap) {
        size_t cap = g_procOrphanCap ? g_procOrphanCap * 2 : 8;
        pid_t* grown = (pid_t*)realloc(g_procOrphans, sizeof(pid_t) * cap);
        if (grown == NULL) return;
        g_procOrphans = grown;
        g_procOrphanCap = cap;
    }
    g_procOrphans[g_procOrphanCount++] = pid;
}
#endif

static FireProc* fire_proc_find(Value handle) {
    if (handle.kind != K_Int) { fire_proc_fail(FIRE_PROC_INVALID_HANDLE, "That is not a process handle."); return NULL; }
    if (handle.i < 0 || (size_t)handle.i >= g_procCount || g_procTable[handle.i] == NULL) { fire_proc_fail(FIRE_PROC_INVALID_HANDLE, "The process has been closed."); return NULL; }
    return g_procTable[handle.i];
}

static int64_t fire_proc_add(FireProc* p) {
    size_t i;
    for (i = 0; i < g_procCount; i++) if (g_procTable[i] == NULL) { g_procTable[i] = p; return (int64_t)i; }
    if (g_procCount == g_procCap) {
        size_t cap = g_procCap ? g_procCap * 2 : 8;
        FireProc** grown = (FireProc**)realloc(g_procTable, sizeof(FireProc*) * cap);
        if (grown == NULL) return fire_proc_fail(FIRE_PROC_OTHER, "Out of memory.");
        g_procTable = grown;
        g_procCap = cap;
    }
    g_procTable[g_procCount] = p;
    return (int64_t)g_procCount++;
}

static void fire_proc_closeEnds(FireProc* p) {
#if defined(FIRE_PROC_POSIX)
    if (p->in >= 0) { close(p->in); p->in = -1; }
    if (p->out >= 0) { close(p->out); p->out = -1; }
    if (p->err >= 0) { close(p->err); p->err = -1; }
#elif defined(FIRE_PROC_WIN32)
    if (p->in) { CloseHandle(p->in); p->in = NULL; }
    if (p->out) { CloseHandle(p->out); p->out = NULL; }
    if (p->err) { CloseHandle(p->err); p->err = NULL; }
#else
    (void)p;
#endif
}

/* whether it has ended (then its exit code is kept) */
static int fire_proc_poll(FireProc* p) {
    if (p->exited) return 1;
#if defined(FIRE_PROC_POSIX)
    {
        int status = 0;
        pid_t r = waitpid(p->pid, &status, WNOHANG);
        if (r == 0) return 0;
        if (r == p->pid) {
            p->exited = 1;
            p->code = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;   /* (a signal: 128 + its number, like the shells and .NET) */
            return 1;
        }
        if (errno == ECHILD) { p->exited = 1; p->code = -1; return 1; }
        return 0;
    }
#elif defined(FIRE_PROC_WIN32)
    {
        DWORD code = 0;
        if (WaitForSingleObject(p->process, 0) != WAIT_OBJECT_0) return 0;
        GetExitCodeProcess(p->process, &code);
        p->exited = 1;
        p->code = (int32_t)code;
        return 1;
    }
#else
    return 1;
#endif
}

static int fire_proc_removeReport(const char* utf8);
static void fire_proc_destroy(FireProc* p) {
    fire_proc_closeEnds(p);
    if (p->report != NULL) { fire_proc_removeReport(p->report); free(p->report); }
#if defined(FIRE_PROC_POSIX)
    if (!fire_proc_poll(p)) fire_proc_addOrphan(p->pid);
#elif defined(FIRE_PROC_WIN32)
    if (p->process) CloseHandle(p->process);
#endif
    free(p);
}

/* The program has ended (the library for the VM stays loaded for the next one): the handles are closed - the processes themselves go on (like .NET). */
static void fire_proc_reset(void) {
    size_t i;
    for (i = 0; i < g_procCount; i++) if (g_procTable[i] != NULL) { fire_proc_destroy(g_procTable[i]); g_procTable[i] = NULL; }
    g_procCount = 0;
#if defined(FIRE_PROC_POSIX)
    fire_proc_reapOrphans();
#endif
}

/* ---- starting ------------------------------------------------------------------------------------------------------------------------------- */
#if defined(FIRE_PROC_POSIX)
static void fire_proc_cloexec(int fd) { fcntl(fd, F_SETFD, fcntl(fd, F_GETFD) | FD_CLOEXEC); }
static void fire_proc_nonblocking(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK); }

static int64_t fire_proc_start(const char* file, char** args, uint32_t argc, const char* cwd, char** env, uint32_t envc, int flags) {
    static int ignored = 0;
    char** argv;
    char** envp = NULL;
    int fds[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   /* in[0..1], out[2..3], err[4..5], report[6..7] */
    int reported[2] = {0, 0};
    ssize_t got;
    pid_t pid;
    uint32_t i;
    FireProc* p;
    int k;
    if (!ignored) { signal(SIGPIPE, SIG_IGN); ignored = 1; }   /* (writing to a process that closed its input is an error, not the end of this program - a fire program ignores it from its start, fire_guardInit; this is for a host that embeds the library) */
    argv = (char**)calloc((size_t)argc + 2, sizeof(char*));
    if (argv == NULL) return fire_proc_fail(FIRE_PROC_OTHER, "Out of memory.");
    argv[0] = (char*)file;
    for (i = 0; i < argc; i++) argv[i + 1] = args[i];
    if (env != NULL) {
        envp = (char**)calloc((size_t)envc / 2 + 1, sizeof(char*));
        if (envp == NULL) { free(argv); return fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); }
        for (i = 0; i + 1 < envc; i += 2) {
            size_t a = strlen(env[i]), b = strlen(env[i + 1]);
            char* e = (char*)malloc(a + b + 2);
            if (e == NULL) break;
            memcpy(e, env[i], a); e[a] = '='; memcpy(e + a + 1, env[i + 1], b + 1);
            envp[i / 2] = e;
        }
    }
    if (((flags & FIRE_PROC_REDIRECT_INPUT) && pipe(&fds[0]) != 0) || ((flags & FIRE_PROC_REDIRECT_OUTPUT) && pipe(&fds[2]) != 0)
        || ((flags & FIRE_PROC_REDIRECT_ERROR) && !(flags & FIRE_PROC_MERGE_ERROR) && pipe(&fds[4]) != 0) || pipe(&fds[6]) != 0) {
        for (k = 0; k < 8; k++) if (fds[k] >= 0) close(fds[k]);
        free(argv); fire_proc_freeStrings(envp);
        return fire_proc_fail2(FIRE_PROC_OTHER, "Could not create a pipe: ", strerror(errno), "");
    }
    for (k = 0; k < 8; k++) if (fds[k] >= 0) fire_proc_cloexec(fds[k]);
    pid = fork();
    if (pid < 0) {
        int e = errno;
        for (k = 0; k < 8; k++) if (fds[k] >= 0) close(fds[k]);
        free(argv); fire_proc_freeStrings(envp);
        return fire_proc_fail2(FIRE_PROC_OTHER, "Could not start a process: ", strerror(e), "");
    }
    if (pid == 0) {
        /* the child: only what is safe after fork, then exec (dup2 gives fds without FD_CLOEXEC) */
        int report[2];
        ssize_t written;
        signal(SIGPIPE, SIG_DFL);   /* (back to the default: a fire program ignores SIGPIPE, `head` or `git` started from it end on it as usual) */
        if (fds[0] >= 0) dup2(fds[0], 0);
        if (fds[3] >= 0) dup2(fds[3], 1);
        if (flags & FIRE_PROC_MERGE_ERROR) { if (fds[3] >= 0) dup2(fds[3], 2); }
        else if (fds[5] >= 0) dup2(fds[5], 2);
        report[1] = 0;   /* 0 exec, 1 chdir */
        if (cwd != NULL && chdir(cwd) != 0) report[1] = 1;
        else {
            if (envp != NULL) environ = envp;
            execvp(file, argv);
        }
        report[0] = errno;
        written = write(fds[7], report, sizeof report);
        (void)written;
        _exit(127);
    }
    free(argv);
    fire_proc_freeStrings(envp);
    close(fds[7]); fds[7] = -1;
    do got = read(fds[6], reported, sizeof reported); while (got < 0 && errno == EINTR);
    close(fds[6]); fds[6] = -1;
    if (got == (ssize_t)sizeof reported) {
        int status;
        int e = reported[0];
        waitpid(pid, &status, 0);
        for (k = 0; k < 8; k++) if (fds[k] >= 0) close(fds[k]);
        if (reported[1] == 1)
            return fire_proc_fail2(e == ENOENT || e == ENOTDIR ? FIRE_PROC_DIRECTORY_NOT_FOUND : e == EACCES ? FIRE_PROC_PERMISSION : FIRE_PROC_OTHER,
                                   "The working directory cannot be used: ", strerror(e), "");
        g_ioError.code = e == ENOENT ? FIRE_PROC_FILE_NOT_FOUND : e == EACCES ? FIRE_PROC_PERMISSION : FIRE_PROC_OTHER;
        snprintf(g_ioError.message, sizeof g_ioError.message, "Could not start '%s': %s", file, strerror(e));
        return -1;
    }
    p = (FireProc*)calloc(1, sizeof(FireProc));
    if (p == NULL) { kill(pid, SIGKILL); for (k = 0; k < 8; k++) if (fds[k] >= 0) close(fds[k]); return fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); }
    p->pid = pid;
    p->in = fds[1]; fds[1] = -1;
    p->out = fds[2]; fds[2] = -1;
    p->err = fds[4]; fds[4] = -1;
    if (p->in >= 0) fire_proc_nonblocking(p->in);
    if (p->out >= 0) fire_proc_nonblocking(p->out);
    if (p->err >= 0) fire_proc_nonblocking(p->err);
    for (k = 0; k < 8; k++) if (fds[k] >= 0) close(fds[k]);   /* (the ends of the child) */
    return fire_proc_add(p);
}
#elif defined(FIRE_PROC_WIN32)
/* UTF-8 -> UTF-16 (malloc) */
static wchar_t* fire_proc_wide(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t* w = (wchar_t*)malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (w == NULL) return NULL;
    if (n <= 0) { w[0] = 0; return w; }
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

/* a growing UTF-16 text */
typedef struct FireWText { wchar_t* data; size_t length, cap; } FireWText;
static void fire_proc_wput(FireWText* t, const wchar_t* s, size_t n) {
    if (t->length + n + 1 > t->cap) {
        size_t cap = t->cap ? t->cap : 256;
        wchar_t* grown;
        while (cap < t->length + n + 1) cap *= 2;
        grown = (wchar_t*)realloc(t->data, sizeof(wchar_t) * cap);
        if (grown == NULL) return;
        t->data = grown;
        t->cap = cap;
    }
    memcpy(t->data + t->length, s, n * sizeof(wchar_t));
    t->length += n;
    t->data[t->length] = 0;
}
static void fire_proc_wputc(FireWText* t, wchar_t c, size_t times) { size_t i; for (i = 0; i < times; i++) fire_proc_wput(t, &c, 1); }

/* one argument of a command line, quoted so that the C runtime of the program splits it back (backslashes count only before a quote) */
static void fire_proc_quoteArg(FireWText* line, const char* utf8) {
    wchar_t* arg = fire_proc_wide(utf8);
    size_t n, i;
    if (arg == NULL) return;
    n = wcslen(arg);
    if (n > 0 && wcspbrk(arg, L" \t\n\v\"") == NULL) { fire_proc_wput(line, arg, n); free(arg); return; }
    fire_proc_wputc(line, L'"', 1);
    for (i = 0;; i++) {
        size_t slashes = 0;
        while (i < n && arg[i] == L'\\') { i++; slashes++; }
        if (i == n) { fire_proc_wputc(line, L'\\', slashes * 2); break; }
        if (arg[i] == L'"') { fire_proc_wputc(line, L'\\', slashes * 2 + 1); fire_proc_wputc(line, L'"', 1); }
        else { fire_proc_wputc(line, L'\\', slashes); fire_proc_wput(line, &arg[i], 1); }
    }
    fire_proc_wputc(line, L'"', 1);
    free(arg);
}

static void fire_proc_errorText(char* out, size_t cap) {
    wchar_t* text = NULL;
    DWORD e = GetLastError();
    size_t n;
    out[0] = 0;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, (LPWSTR)&text, 0, NULL);
    if (text == NULL) return;
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out, (int)cap, NULL, NULL);
    out[cap - 1] = 0;
    LocalFree(text);
    n = strlen(out);
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' ' || out[n - 1] == '.')) out[--n] = 0;
}

static int64_t fire_proc_start(const char* file, char** args, uint32_t argc, const char* cwd, char** env, uint32_t envc, int flags) {
    SECURITY_ATTRIBUTES sa;
    HANDLE ends[6] = {NULL, NULL, NULL, NULL, NULL, NULL};   /* in read/write, out read/write, err read/write */
    DWORD noWait = PIPE_READMODE_BYTE | PIPE_NOWAIT;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD creation = CREATE_UNICODE_ENVIRONMENT;
    FireWText line = {NULL, 0, 0}, block = {NULL, 0, 0};
    wchar_t* dir = NULL;
    char why[160];
    uint32_t i;
    int k;
    BOOL started;
    FireProc* p;
    sa.nLength = sizeof sa; sa.lpSecurityDescriptor = NULL; sa.bInheritHandle = TRUE;
    if (((flags & FIRE_PROC_REDIRECT_INPUT) && !CreatePipe(&ends[0], &ends[1], &sa, 0)) || ((flags & FIRE_PROC_REDIRECT_OUTPUT) && !CreatePipe(&ends[2], &ends[3], &sa, 0))
        || ((flags & FIRE_PROC_REDIRECT_ERROR) && !(flags & FIRE_PROC_MERGE_ERROR) && !CreatePipe(&ends[4], &ends[5], &sa, 0))) {
        fire_proc_errorText(why, sizeof why);
        for (k = 0; k < 6; k++) if (ends[k]) CloseHandle(ends[k]);
        return fire_proc_fail2(FIRE_PROC_OTHER, "Could not create a pipe: ", why, "");
    }
    /* the ends of this program are not inherited, and do not wait */
    if (ends[1]) { SetHandleInformation(ends[1], HANDLE_FLAG_INHERIT, 0); SetNamedPipeHandleState(ends[1], &noWait, NULL, NULL); }
    if (ends[2]) { SetHandleInformation(ends[2], HANDLE_FLAG_INHERIT, 0); SetNamedPipeHandleState(ends[2], &noWait, NULL, NULL); }
    if (ends[4]) { SetHandleInformation(ends[4], HANDLE_FLAG_INHERIT, 0); SetNamedPipeHandleState(ends[4], &noWait, NULL, NULL); }
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (flags & FIRE_PROC_HIDDEN) {
        /* no window: a console program gets a console without one, a program with a window starts hidden */
        creation |= CREATE_NO_WINDOW;
        si.dwFlags |= STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
    } else if ((flags & FIRE_PROC_HIDDEN_WITHOUT_CONSOLE) && GetConsoleWindow() == NULL) {
        /* (no SW_HIDE: Windows would take it for the first window the program shows - only the console is not wanted) */
        creation |= CREATE_NO_WINDOW;
        flags |= FIRE_PROC_HIDDEN;
    } else if (flags & FIRE_PROC_NEW_CONSOLE) creation |= CREATE_NEW_CONSOLE;
    if (flags & ((int)FIRE_PROC_REDIRECT_INPUT | (int)FIRE_PROC_REDIRECT_OUTPUT | (int)FIRE_PROC_REDIRECT_ERROR | (int)FIRE_PROC_HIDDEN)) {
        /* (hidden: the streams that are not redirected are this program's - named, so that they are not those of the console it gets) */
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdInput = ends[0] ? ends[0] : GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = ends[3] ? ends[3] : GetStdHandle(STD_OUTPUT_HANDLE);
        si.hStdError = (flags & FIRE_PROC_MERGE_ERROR) && ends[3] ? ends[3] : ends[5] ? ends[5] : GetStdHandle(STD_ERROR_HANDLE);
    }
    fire_proc_quoteArg(&line, file);
    for (i = 0; i < argc; i++) { fire_proc_wputc(&line, L' ', 1); fire_proc_quoteArg(&line, args[i]); }
    if (env != NULL) {
        for (i = 0; i + 1 < envc; i += 2) {
            wchar_t* name = fire_proc_wide(env[i]);
            wchar_t* value = fire_proc_wide(env[i + 1]);
            if (name != NULL && value != NULL) {
                fire_proc_wput(&block, name, wcslen(name));
                fire_proc_wputc(&block, L'=', 1);
                fire_proc_wput(&block, value, wcslen(value));
                fire_proc_wputc(&block, 0, 1);
            }
            free(name); free(value);
        }
        fire_proc_wputc(&block, 0, block.length == 0 ? 2 : 1);
    }
    if (cwd != NULL) dir = fire_proc_wide(cwd);
    ZeroMemory(&pi, sizeof pi);
    started = line.data != NULL && CreateProcessW(NULL, line.data, NULL, NULL, TRUE, creation, env != NULL ? (LPVOID)block.data : NULL, dir, &si, &pi);
    free(line.data); free(block.data); free(dir);
    if (!started) {
        DWORD e = GetLastError();
        fire_proc_errorText(why, sizeof why);
        for (k = 0; k < 6; k++) if (ends[k]) CloseHandle(ends[k]);
        if (cwd != NULL && e == ERROR_DIRECTORY) return fire_proc_fail2(FIRE_PROC_DIRECTORY_NOT_FOUND, "The working directory cannot be used: ", why, "");
        g_ioError.code = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? FIRE_PROC_FILE_NOT_FOUND : e == ERROR_ACCESS_DENIED ? FIRE_PROC_PERMISSION : FIRE_PROC_OTHER;
        snprintf(g_ioError.message, sizeof g_ioError.message, "Could not start '%s': %s", file, why);
        return -1;
    }
    CloseHandle(pi.hThread);
    if (ends[0]) CloseHandle(ends[0]);   /* (the ends of the child) */
    if (ends[3]) CloseHandle(ends[3]);
    if (ends[5]) CloseHandle(ends[5]);
    p = (FireProc*)calloc(1, sizeof(FireProc));
    if (p == NULL) { TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hProcess); return fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); }
    p->process = pi.hProcess;
    p->pid = pi.dwProcessId;
    p->in = ends[1]; p->out = ends[2]; p->err = ends[4];
    return fire_proc_add(p);
}
#endif

/* ---- elevated: as another user (root, an administrator) after the question of the system (docs/stdlib/process.md#elevated-as-root-or-administrator) ------------------------
 * The command that runs `file args` elevated is built here word by word, never as a shell line of unescaped text:
 *   pkexec     [pkexec, file, args...]                      with a working directory: [pkexec, /bin/sh, -c, FIRE_PROC_CD, sh, dir, file, args...]
 *   sudo       [sudo, -A, --, file, args...]                (only with SUDO_ASKPASS: the password comes from that program, not from a terminal)
 *   osascript  [osascript, -e, do shell script "..." with administrator privileges without altering line endings] - the only text in between: every
 *              word quoted for sh ('...', a ' becomes '\''), that line as an AppleScript string ("...", \ and " escaped)
 *   runas      ShellExecuteExW(verb "runas", file, the arguments quoted by the rules of the C runtime, SEE_MASK_NOCLOSEPROCESS) - no pipes possible
 * `file` without a / is looked up in PATH first (pkexec, sudo and osascript give the program a PATH of their own). */
enum { FIRE_PROC_ELEVATION_UNAVAILABLE = 9, FIRE_PROC_ELEVATION_DENIED = 10 };
#define FIRE_PROC_ELEVATED_EXITCODE 16   /* (osascript: the output with the error, then "\nfire-exit:<code>" - RunElevated takes the exit code back) */
#define FIRE_PROC_CD "cd \"$1\" || exit 1; shift; exec \"$@\""

typedef struct FireText { char* data; size_t length, cap; int failed; } FireText;
static void fire_proc_put(FireText* t, const char* s, size_t n) {
    if (t->failed) return;
    if (t->length + n + 1 > t->cap) {
        size_t cap = t->cap ? t->cap : 128;
        char* grown;
        while (cap < t->length + n + 1) cap *= 2;
        grown = (char*)realloc(t->data, cap);
        if (grown == NULL) { t->failed = 1; return; }
        t->data = grown;
        t->cap = cap;
    }
    memcpy(t->data + t->length, s, n);
    t->length += n;
    t->data[t->length] = 0;
}
static void fire_proc_puts(FireText* t, const char* s) { fire_proc_put(t, s, strlen(s)); }

/* one word for sh: in single quotes (nothing is special there); a single quote ends them, comes escaped and opens them again */
static void fire_proc_shQuote(FireText* t, const char* s) {
    fire_proc_put(t, "'", 1);
    for (; *s; s++) {
        if (*s == '\'') fire_proc_puts(t, "'\\''");
        else fire_proc_put(t, s, 1);
    }
    fire_proc_put(t, "'", 1);
}

/* an AppleScript string literal: in double quotes, backslash and double quote escaped (the rest - $, `, ;, newlines - is text there) */
static void fire_proc_appleQuote(FireText* t, const char* s) {
    fire_proc_put(t, "\"", 1);
    for (; *s; s++) {
        if (*s == '\\' || *s == '"') fire_proc_put(t, "\\", 1);
        fire_proc_put(t, s, 1);
    }
    fire_proc_put(t, "\"", 1);
}

/* one argument by the rules of the C runtime of Windows (CommandLineToArgvW, the parameters of ShellExecuteEx): quotes around it when it is empty or has a
 * blank, tab or quote; backslashes count only before a quote (doubled there, and one more for a quote). The bytes of UTF-8 after the first are never a
 * blank, a quote or a backslash, so the rules hold for the text. */
static void fire_proc_crtQuote(FireText* t, const char* arg) {
    size_t n = strlen(arg), i, k;
    if (n > 0 && strpbrk(arg, " \t\n\v\"") == NULL) { fire_proc_put(t, arg, n); return; }
    fire_proc_put(t, "\"", 1);
    for (i = 0;; i++) {
        size_t slashes = 0;
        while (i < n && arg[i] == '\\') { i++; slashes++; }
        if (i == n) { for (k = 0; k < slashes * 2; k++) fire_proc_put(t, "\\", 1); break; }
        if (arg[i] == '"') { for (k = 0; k < slashes * 2 + 1; k++) fire_proc_put(t, "\\", 1); fire_proc_put(t, "\"", 1); }
        else { for (k = 0; k < slashes; k++) fire_proc_put(t, "\\", 1); fire_proc_put(t, &arg[i], 1); }
    }
    fire_proc_put(t, "\"", 1);
}

static char* fire_proc_dup(const char* s) {
    size_t n = strlen(s);
    char* d = (char*)malloc(n + 1);
    if (d != NULL) memcpy(d, s, n + 1);
    return d;
}

/* a working directory that begins with '-' would be an option of cd: "./-..." (malloc) */
static char* fire_proc_cdDir(const char* cwd) {
    FireText d = {NULL, 0, 0, 0};
    if (cwd[0] == '-') fire_proc_puts(&d, "./");
    fire_proc_puts(&d, cwd);
    if (d.failed) { free(d.data); return NULL; }
    return d.data;
}

/* `which`: the path of `name` in the folders of `path` (NULL: PATH of this program) - a name with a / (on Windows also \ or :) as it is; a regular file
 * that may be executed; on Windows with the extensions of PATHEXT when the name has none. NULL when there is none (malloc'd otherwise). An empty entry of
 * PATH (the current folder) is skipped: what runs elevated is never taken from the current folder by accident. */
#if defined(FIRE_PROC_POSIX)
#include <sys/stat.h>
static int fire_proc_isProgram(const char* p) {
    struct stat s;
    return stat(p, &s) == 0 && S_ISREG(s.st_mode) && access(p, X_OK) == 0;
}
#elif defined(FIRE_PROC_WIN32)
static int fire_proc_isProgram(const char* p) {
    wchar_t* w = fire_proc_wide(p);
    DWORD a = w != NULL ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    free(w);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
#endif
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
/* `base` (a path without an extension) as a program: as it is, or (Windows, no extension) with one of PATHEXT */
static char* fire_proc_programAt(FireText* t, int tryExtensions) {
    if (t->failed) return NULL;
    if (fire_proc_isProgram(t->data)) return t->data;
#if defined(FIRE_PROC_WIN32)
    if (tryExtensions) {
        const char* e = getenv("PATHEXT");
        size_t base = t->length;
        if (e == NULL || e[0] == 0) e = ".COM;.EXE;.BAT;.CMD";
        while (*e) {
            size_t m = strcspn(e, ";");
            t->length = base;
            t->data[base] = 0;
            if (m > 0) {
                fire_proc_put(t, e, m);
                if (t->failed) return NULL;
                if (fire_proc_isProgram(t->data)) return t->data;
            }
            e += m;
            if (*e == ';') e++;
        }
    }
#else
    (void)tryExtensions;
#endif
    return NULL;
}

static char* fire_proc_which(const char* name, const char* path) {
#if defined(FIRE_PROC_WIN32)
    const char* sep = ";";
    const char* slash = "\\";
    const char* dot = strrchr(name, '.');
    int tryExtensions = dot == NULL || strpbrk(dot, "/\\") != NULL;
    int hasDir = strpbrk(name, "/\\:") != NULL;
#else
    const char* sep = ":";
    const char* slash = "/";
    int tryExtensions = 0;
    int hasDir = strchr(name, '/') != NULL;
#endif
    if (name[0] == 0) return NULL;
    if (hasDir) {
        FireText t = {NULL, 0, 0, 0};
        char* found;
        fire_proc_puts(&t, name);
        found = fire_proc_programAt(&t, tryExtensions);
        if (found == NULL) free(t.data);
        return found;
    }
    if (path == NULL) path = getenv("PATH");
    if (path == NULL) return NULL;
    while (*path) {
        size_t n = strcspn(path, sep);
        if (n > 0) {
            FireText t = {NULL, 0, 0, 0};
            char* found;
            char last = path[n - 1];
            fire_proc_put(&t, path, n);
            if (last != '/' && last != slash[0]) fire_proc_puts(&t, slash);
            fire_proc_puts(&t, name);
            found = fire_proc_programAt(&t, tryExtensions);
            if (found != NULL) return found;
            free(t.data);
        }
        path += n;
        if (*path) path++;
    }
    return NULL;
}
#endif

/* the words that run `file args` elevated (see above; "sh": only the line for sh, "runas": [file, the parameters]); NULL and the error when that cannot be.
 * `file` is used as it is (fire_proc_StartElevated has looked it up). */
static char** fire_proc_elevatedArgv(const char* method, const char* tool, const char* file, char** args, uint32_t argc, const char* cwd, int flags, uint32_t* count) {
    char** out;
    uint32_t n = 0, i;
    int ok = 1;
    *count = 0;
    out = (char**)calloc((size_t)argc + 12, sizeof(char*));
    if (out == NULL) { fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); return NULL; }
#define FIRE_PROC_ADD(s) do { if (ok && (out[n] = fire_proc_dup(s)) != NULL) n++; else ok = 0; } while (0)
#define FIRE_PROC_TAKE(s) do { char* taken_ = (s); if (ok && taken_ != NULL) out[n++] = taken_; else { free(taken_); ok = 0; } } while (0)
    if (strcmp(method, "pkexec") == 0 || strcmp(method, "sudo") == 0) {
        if (tool == NULL || tool[0] == 0) { free(out); fire_proc_fail2(FIRE_PROC_ELEVATION_UNAVAILABLE, "There is no ", method, " on this system."); return NULL; }
        FIRE_PROC_ADD(tool);
        if (method[0] == 's') { FIRE_PROC_ADD("-A"); FIRE_PROC_ADD("--"); }
        if (cwd != NULL) {
            FIRE_PROC_ADD("/bin/sh"); FIRE_PROC_ADD("-c"); FIRE_PROC_ADD(FIRE_PROC_CD); FIRE_PROC_ADD("sh");
            FIRE_PROC_TAKE(fire_proc_cdDir(cwd));
        }
        FIRE_PROC_ADD(file);
        for (i = 0; i < argc; i++) FIRE_PROC_ADD(args[i]);
    } else if (strcmp(method, "osascript") == 0 || strcmp(method, "sh") == 0) {
        FireText line = {NULL, 0, 0, 0}, script = {NULL, 0, 0, 0};
        if (flags & FIRE_PROC_ELEVATED_EXITCODE) fire_proc_puts(&line, "{ ");
        if (cwd != NULL) {
            char* dir = fire_proc_cdDir(cwd);
            if (dir == NULL) line.failed = 1;
            else { fire_proc_puts(&line, "cd "); fire_proc_shQuote(&line, dir); fire_proc_puts(&line, " && "); free(dir); }
        }
        fire_proc_shQuote(&line, file);
        for (i = 0; i < argc; i++) { fire_proc_puts(&line, " "); fire_proc_shQuote(&line, args[i]); }
        if (flags & FIRE_PROC_ELEVATED_EXITCODE) fire_proc_puts(&line, "; } 2>&1; printf '\\nfire-exit:%d' \"$?\"");
        if (line.failed) { free(line.data); free(out); fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); return NULL; }
        if (method[0] == 's') { out[n++] = line.data; *count = n; return out; }
        if (tool == NULL || tool[0] == 0) { free(line.data); free(out); fire_proc_fail(FIRE_PROC_ELEVATION_UNAVAILABLE, "There is no osascript on this system."); return NULL; }
        fire_proc_puts(&script, "do shell script ");
        fire_proc_appleQuote(&script, line.data);
        fire_proc_puts(&script, " with administrator privileges without altering line endings");
        free(line.data);
        if (script.failed) { free(script.data); free(out); fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); return NULL; }
        FIRE_PROC_ADD(tool); FIRE_PROC_ADD("-e");
        FIRE_PROC_TAKE(script.data);
    } else if (strcmp(method, "runas") == 0) {
        FireText params = {NULL, 0, 0, 0};
        fire_proc_puts(&params, "");
        for (i = 0; i < argc; i++) { if (i > 0) fire_proc_puts(&params, " "); fire_proc_crtQuote(&params, args[i]); }
        FIRE_PROC_ADD(file);
        if (params.failed) { free(params.data); ok = 0; } else FIRE_PROC_TAKE(params.data);
    } else {
        free(out);
        fire_proc_fail2(FIRE_PROC_ELEVATION_UNAVAILABLE, "Unknown way to start a process elevated: '", method, "'.");
        return NULL;
    }
#undef FIRE_PROC_ADD
#undef FIRE_PROC_TAKE
    if (!ok) { fire_proc_freeStrings(out); fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); return NULL; }
    *count = n;
    return out;
}

/* whether this program runs as root / as an elevated administrator */
static int fire_proc_isElevated(void) {
#if defined(FIRE_PROC_POSIX)
    return geteuid() == 0;
#elif defined(FIRE_PROC_WIN32)
    HANDLE token = NULL;
    TOKEN_ELEVATION e;
    DWORD size = 0;
    int result = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 0;
    if (GetTokenInformation(token, TokenElevation, &e, sizeof e, &size)) result = e.TokenIsElevated != 0;
    CloseHandle(token);
    return result;
#else
    return 0;
#endif
}

#if defined(FIRE_PROC_WIN32)
/* ShellExecuteExW with "runas": the question of UAC, a handle of the process (no pipes: the elevated process gets a console of its own) */
static int64_t fire_proc_startRunas(const char* file, const char* params, const char* cwd) {
    SHELLEXECUTEINFOW info;
    wchar_t* wfile = fire_proc_wide(file);
    wchar_t* wparams = fire_proc_wide(params);
    wchar_t* wdir = cwd != NULL ? fire_proc_wide(cwd) : NULL;
    BOOL started;
    DWORD e;
    char why[160];
    FireProc* p;
    if (wfile == NULL || wparams == NULL || (cwd != NULL && wdir == NULL)) { free(wfile); free(wparams); free(wdir); return fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); }
    ZeroMemory(&info, sizeof info);
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = wfile;
    info.lpParameters = wparams;
    info.lpDirectory = wdir;
    info.nShow = SW_SHOWNORMAL;
    /* (Windows asks the user, which takes as long as they think: the other fire threads - the one with the window - go on meanwhile) */
#if defined(FIRE_THREADS) || defined(FIRE_LIBRARY)
    gilRelease();
#endif
    started = ShellExecuteExW(&info);
    e = GetLastError();
#if defined(FIRE_THREADS) || defined(FIRE_LIBRARY)
    gilAcquire();
#endif
    free(wfile); free(wparams); free(wdir);
    if (!started) {
        SetLastError(e);
        fire_proc_errorText(why, sizeof why);
        if (e == ERROR_CANCELLED) return fire_proc_fail2(FIRE_PROC_ELEVATION_DENIED, "Starting '", file, "' as administrator was declined.");
        g_ioError.code = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? FIRE_PROC_FILE_NOT_FOUND : e == ERROR_DIRECTORY ? FIRE_PROC_DIRECTORY_NOT_FOUND
                       : e == ERROR_ACCESS_DENIED ? FIRE_PROC_PERMISSION : FIRE_PROC_OTHER;
        snprintf(g_ioError.message, sizeof g_ioError.message, "Could not start '%s' as administrator: %s", file, why);
        return -1;
    }
    if (info.hProcess == NULL) return fire_proc_fail2(FIRE_PROC_OTHER, "'", file, "' was handed to another program (no process to wait for).");
    p = (FireProc*)calloc(1, sizeof(FireProc));
    if (p == NULL) { CloseHandle(info.hProcess); return fire_proc_fail(FIRE_PROC_OTHER, "Out of memory."); }
    p->process = info.hProcess;
    p->pid = GetProcessId(info.hProcess);
    return fire_proc_add(p);
}
#endif

/* ---- the natives --------------------------------------------------------------------------------------------------------------------------- */
static Value fire_proc_LastError(void) { return Int(g_ioError.code); }
static Value fire_proc_LastErrorMessage(OwnList* list) { return newStrFromUtf8((const uint8_t*)g_ioError.message, strlen(g_ioError.message), list); }
static Value fire_proc_OpenCount(void) {
    int64_t n = 0;
    size_t i;
    for (i = 0; i < g_procCount; i++) if (g_procTable[i] != NULL) n++;
    return Int(n);
}
static Value fire_proc_Supported(void) {
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    return Bool(true);
#else
    return Bool(false);
#endif
}

static void fire_proc_record(int64_t pid);
/* Start(file, args[], workingDirectory or undefined, environment [name, value, ...] or undefined, flags) -> handle, -1 on an error. */
static Value fire_proc_Start(Value file, Value args, Value cwd, Value env, Value flags) {
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    char* fileText;
    char* dir = NULL;
    char** argList;
    char** envList;
    uint32_t argc, envc;
    int argsOk, envOk;
    int64_t h;
    if (file.kind != K_String || strOf(file)->length == 0) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The program to start is missing."));
    if (cwd.kind != K_Undefined && cwd.kind != K_String) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The working directory must be a string."));
    argList = fire_proc_strings(args, &argc, &argsOk);
    envList = fire_proc_strings(env, &envc, &envOk);
    if (!argsOk || !envOk) {
        fire_proc_freeStrings(argList); fire_proc_freeStrings(envList);
        return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, argsOk ? "The environment variables must be strings." : "The arguments must be strings."));
    }
    fileText = fire_proc_utf8(file);
    if (cwd.kind == K_String) dir = fire_proc_utf8(cwd);
#if defined(FIRE_PROC_POSIX)
    fire_proc_reapOrphans();
#endif
    h = fileText != NULL ? fire_proc_start(fileText, argList, argc, dir, env.kind == K_Array ? envList : NULL, envc, flags.kind == K_Int ? (int)flags.i : 0)
                         : fire_proc_fail(FIRE_PROC_OTHER, "Out of memory.");
    free(fileText); free(dir);
    fire_proc_freeStrings(argList); fire_proc_freeStrings(envList);
    if (h >= 0) {
        fire_proc_record((int64_t)g_procTable[h]->pid);   /* (this program belongs to an owned tree: the owner can end what it started) */
        fire_proc_ok();
    }
    return Int(h);
#else
    (void)file; (void)args; (void)cwd; (void)env; (void)flags;
    return Int(fire_proc_fail(FIRE_PROC_NOT_SUPPORTED, "This platform cannot start processes."));
#endif
}

/* ---- what a running process uses (Process.CpuTimeOf, Process.MemoryOf): by its id, any process this program may look at ----------------------
 * Windows: GetProcessTimes (user + kernel time) and K32GetProcessMemoryInfo (the working set) on a handle of OpenProcess with
 * PROCESS_QUERY_LIMITED_INFORMATION; macOS: proc_pidinfo PROC_PIDTASKINFO (pti_total_user + pti_total_system in the units of mach_absolute_time,
 * pti_resident_size); Linux: /proc/<pid>/stat (utime + stime in clock ticks) and /proc/<pid>/statm (resident pages). -1: not known (no such process,
 * not allowed, a platform without processes). */
#if defined(FIRE_PROC_WIN32)
#include <psapi.h>
typedef BOOL (WINAPI* FireProcMemoryInfoFn)(HANDLE, PPROCESS_MEMORY_COUNTERS, DWORD);
#elif defined(__APPLE__) && defined(FIRE_PROC_POSIX)
#include <libproc.h>
#include <mach/mach_time.h>
#endif

static int64_t fire_proc_cpuTimeMs(int64_t pid) {
#if defined(FIRE_PROC_WIN32)
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    FILETIME created, exited, kernel, user;
    int64_t ms = -1;
    if (h == NULL) return -1;
    if (GetProcessTimes(h, &created, &exited, &kernel, &user)) {
        uint64_t k = ((uint64_t)kernel.dwHighDateTime << 32) | kernel.dwLowDateTime;
        uint64_t u = ((uint64_t)user.dwHighDateTime << 32) | user.dwLowDateTime;
        ms = (int64_t)((k + u) / 10000u);   /* (100 ns units) */
    }
    CloseHandle(h);
    return ms;
#elif defined(__APPLE__) && defined(FIRE_PROC_POSIX)
    struct proc_taskinfo ti;
    mach_timebase_info_data_t tb;
    uint64_t units;
    if (proc_pidinfo((int)pid, PROC_PIDTASKINFO, 0, &ti, (int)sizeof ti) != (int)sizeof ti) return -1;
    if (mach_timebase_info(&tb) != 0 || tb.denom == 0) { tb.numer = 1; tb.denom = 1; }
    units = ti.pti_total_user + ti.pti_total_system;
    return (int64_t)(units / 1000000u * tb.numer / tb.denom);
#elif defined(FIRE_PROC_POSIX)
    char path[64], line[1024];
    FILE* f;
    size_t n;
    const char* p;
    unsigned long long utime = 0, stime = 0;
    long hz = sysconf(_SC_CLK_TCK);
    int field = 0;
    snprintf(path, sizeof path, "/proc/%lld/stat", (long long)pid);
    f = fopen(path, "r");
    if (f == NULL) return -1;
    n = fread(line, 1, sizeof line - 1, f);
    fclose(f);
    line[n] = 0;
    p = strrchr(line, ')');   /* (the name in brackets may hold spaces) */
    if (p == NULL || hz <= 0) return -1;
    for (p = p + 1; *p; p++) {
        if (*p != ' ') continue;
        field++;   /* the field after the name is the 3rd: state */
        if (field == 12) utime = strtoull(p + 1, NULL, 10);
        else if (field == 13) { stime = strtoull(p + 1, NULL, 10); break; }
    }
    if (field < 13) return -1;
    return (int64_t)((utime + stime) * 1000u / (unsigned long long)hz);
#else
    (void)pid;
    return -1;
#endif
}

static int64_t fire_proc_memoryBytes(int64_t pid) {
#if defined(FIRE_PROC_WIN32)
    static FireProcMemoryInfoFn info = NULL;
    HANDLE h;
    PROCESS_MEMORY_COUNTERS pmc;
    int64_t bytes = -1;
    if (info == NULL) info = (FireProcMemoryInfoFn)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32GetProcessMemoryInfo");
    if (info == NULL) return -1;
    h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (h == NULL) return -1;
    memset(&pmc, 0, sizeof pmc);
    if (info(h, &pmc, (DWORD)sizeof pmc)) bytes = (int64_t)pmc.WorkingSetSize;
    CloseHandle(h);
    return bytes;
#elif defined(__APPLE__) && defined(FIRE_PROC_POSIX)
    struct proc_taskinfo ti;
    if (proc_pidinfo((int)pid, PROC_PIDTASKINFO, 0, &ti, (int)sizeof ti) != (int)sizeof ti) return -1;
    return (int64_t)ti.pti_resident_size;
#elif defined(FIRE_PROC_POSIX)
    char path[64];
    FILE* f;
    unsigned long long size = 0, resident = 0;
    long page = sysconf(_SC_PAGESIZE);
    snprintf(path, sizeof path, "/proc/%lld/statm", (long long)pid);
    f = fopen(path, "r");
    if (f == NULL) return -1;
    if (fscanf(f, "%llu %llu", &size, &resident) != 2) resident = 0;
    fclose(f);
    if (page <= 0 || resident == 0) return -1;
    return (int64_t)(resident * (unsigned long long)page);
#else
    (void)pid;
    return -1;
#endif
}

static Value fire_proc_CpuTime(Value pid) { return Int(pid.kind == K_Int && pid.i > 0 ? fire_proc_cpuTimeMs(pid.i) : -1); }
static Value fire_proc_Memory(Value pid) { return Int(pid.kind == K_Int && pid.i > 0 ? fire_proc_memoryBytes(pid.i) : -1); }

/* ---- owned processes (ProcessOptions.Owned, Process.KillTree; docs/stdlib/process.md#owned-processes) ------------------------------------------
 * A process started Owned gets FIRE_OWNER_PID (the pid of this program: forge and the VM end with it - native/base/fire_lifeline.h) and
 * FIRE_PROCESS_REPORT, a file of this bridge (NewReport) in front of the reports this program belongs to itself. Into each of those files every VM
 * writes "<pid> <stamp>" of itself when it starts, and this bridge the line of every process it starts (fire_proc_record); KillRecorded ends the
 * processes of a report - only one that still has the start time (the stamp) of its line, so a pid that went to another process is left alone.
 * The rules are those of native/base/fire_lifeline.h (built apart from this file). */
static uint64_t fire_proc_stamp(int64_t pid) {
#if defined(FIRE_PROC_WIN32)
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    FILETIME created, exited, kernel, user;
    uint64_t t = 0;
    if (h == NULL) return 0;
    if (GetProcessTimes(h, &created, &exited, &kernel, &user)) t = ((uint64_t)created.dwHighDateTime << 32) | created.dwLowDateTime;
    CloseHandle(h);
    return t;
#elif defined(__APPLE__) && defined(FIRE_PROC_POSIX)
    struct proc_bsdinfo bi;
    if (proc_pidinfo((int)pid, PROC_PIDTBSDINFO, 0, &bi, (int)sizeof bi) != (int)sizeof bi) return 0;
    return (uint64_t)bi.pbi_start_tvsec * 1000000u + (uint64_t)bi.pbi_start_tvusec;
#elif defined(__linux__) && defined(FIRE_PROC_POSIX)
    char path[64], buf[1024];
    FILE* f;
    size_t n;
    char* p;
    int field;
    snprintf(path, sizeof path, "/proc/%lld/stat", (long long)pid);
    f = fopen(path, "r");
    if (f == NULL) return 0;
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    p = strrchr(buf, ')');
    if (p == NULL) return 0;
    p++;
    for (field = 3; field <= 22 && *p; field++) {
        while (*p == ' ') p++;
        if (field == 22) return (uint64_t)strtoull(p, NULL, 10);
        while (*p && *p != ' ') p++;
    }
    return 0;
#else
    (void)pid;
    return 0;
#endif
}

#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
static FILE* fire_proc_openReport(const char* utf8, const char* mode) {
#if defined(FIRE_PROC_WIN32)
    wchar_t* w = fire_proc_wide(utf8);
    wchar_t m[4] = {0, 0, 0, 0};
    FILE* f;
    if (w == NULL) return NULL;
    m[0] = (wchar_t)mode[0]; m[1] = (wchar_t)mode[1];
    f = _wfopen(w, m);
    free(w);
    return f;
#else
    return fopen(utf8, mode);
#endif
}
/* whether `path` (`n` bytes, UTF-8) may be a report: an absolute path without control characters - an empty, relative or garbled entry of
 * FIRE_PROCESS_REPORT is never written to (it would land in the working folder; native/base/fire_lifeline.h has the same rule) */
static int fire_proc_trustedReport(const char* path, size_t n) {
    size_t i;
    if (n == 0 || n >= 4096) return 0;
    for (i = 0; i < n; i++) if ((unsigned char)path[i] < 0x20 || path[i] == 0x7f) return 0;
#if defined(FIRE_PROC_WIN32)
    if (n >= 3 && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':' && (path[2] == '\\' || path[2] == '/')) return 1;
    return n >= 3 && (path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '/') && path[2] != '\\' && path[2] != '/';   /* (\\server\share\...) */
#else
    return path[0] == '/';
#endif
}
/* the files of FIRE_PROCESS_REPORT of this program that may be written (fire_proc_trustedReport): UTF-8, malloc'd, each ended by 0, the list ended by
 * an empty one (a second 0); NULL: none */
static char* fire_proc_reports(void) {
    char* text;
    char* out;
    const char* p;
    size_t n, len = 0;
    char sep;
#if defined(FIRE_PROC_WIN32)
    wchar_t list[8192];
    DWORD w = GetEnvironmentVariableW(L"FIRE_PROCESS_REPORT", list, (DWORD)(sizeof list / sizeof list[0]));
    int bytes;
    if (w == 0 || w >= sizeof list / sizeof list[0]) return NULL;
    bytes = WideCharToMultiByte(CP_UTF8, 0, list, -1, NULL, 0, NULL, NULL);
    if (bytes <= 0) return NULL;
    text = (char*)malloc((size_t)bytes);
    if (text == NULL) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, list, -1, text, bytes, NULL, NULL);
    text[bytes - 1] = 0;
    sep = ';';
#else
    const char* v = getenv("FIRE_PROCESS_REPORT");
    if (v == NULL || *v == 0) return NULL;
    text = (char*)malloc(strlen(v) + 1);
    if (text == NULL) return NULL;
    memcpy(text, v, strlen(v) + 1);
    sep = ':';
#endif
    n = strlen(text);
    out = (char*)malloc(n + 2);   /* (every entry with its 0, and the closing 0) */
    if (out == NULL) { free(text); return NULL; }
    for (p = text; ; ) {
        const char* end = strchr(p, sep);
        size_t k = end != NULL ? (size_t)(end - p) : strlen(p);
        if (fire_proc_trustedReport(p, k)) { memcpy(out + len, p, k); out[len + k] = 0; len += k + 1; }
        if (end == NULL) break;
        p = end + 1;
    }
    out[len] = 0;
    free(text);
    if (len == 0) { free(out); return NULL; }
    return out;
}
#endif

static void fire_proc_record(int64_t pid) {
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    char* list = fire_proc_reports();
    char* path;
    char line[64];
    if (list == NULL) return;
    snprintf(line, sizeof line, "%lld %llu\n", (long long)pid, (unsigned long long)fire_proc_stamp(pid));
    for (path = list; *path; path += strlen(path) + 1) {
        FILE* f = fire_proc_openReport(path, "ab");
        if (f != NULL) { fputs(line, f); fclose(f); }
    }
    free(list);
#else
    (void)pid;
#endif
}

static Value fire_proc_SelfId(void) {
#if defined(FIRE_PROC_WIN32)
    return Int((int64_t)GetCurrentProcessId());
#elif defined(FIRE_PROC_POSIX)
    return Int((int64_t)getpid());
#else
    return Int(-1);
#endif
}

/* at the end of the program the reports of the handles that are still open go (an owned process ends with this program anyway) */
static void fire_proc_dropReports(void) {
    size_t i;
    for (i = 0; i < g_procCount; i++) {
        FireProc* p = g_procTable[i];
        if (p != NULL && p->report != NULL) { fire_proc_removeReport(p->report); free(p->report); p->report = NULL; }
    }
}

/* a new, empty report file in the temporary folder -> its path (undefined on an error) */
static Value fire_proc_NewReport(OwnList* list) {
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    static unsigned counter = 0;
    static int atEnd = 0;
    char dir[4096], path[4200];
    FILE* f;
    int64_t self = fire_proc_SelfId().i;
#if defined(FIRE_PROC_WIN32)
    wchar_t wdir[MAX_PATH + 1];
    DWORD n = GetTempPathW(MAX_PATH + 1, wdir);
    if (n == 0 || n > MAX_PATH || WideCharToMultiByte(CP_UTF8, 0, wdir, -1, dir, (int)sizeof dir, NULL, NULL) <= 0) { fire_proc_fail(FIRE_PROC_OTHER, "No temporary folder."); return Undef(); }
    if (dir[0] && (dir[strlen(dir) - 1] == '\\' || dir[strlen(dir) - 1] == '/')) dir[strlen(dir) - 1] = 0;
    snprintf(path, sizeof path, "%s\\fire-owned-%lld-%u.pids", dir, (long long)self, ++counter);
#else
    const char* t = getenv("TMPDIR");
    snprintf(dir, sizeof dir, "%s", t != NULL && t[0] == '/' ? t : "/tmp");   /* (a relative TMPDIR: the report would not be trusted - fire_proc_trustedReport) */
    if (dir[0] && dir[strlen(dir) - 1] == '/' && strlen(dir) > 1) dir[strlen(dir) - 1] = 0;
    snprintf(path, sizeof path, "%s/fire-owned-%lld-%u.pids", dir, (long long)self, ++counter);
#endif
    if (!atEnd) { atEnd = 1; atexit(fire_proc_dropReports); }
    f = fire_proc_openReport(path, "wb");
    if (f == NULL) { fire_proc_fail2(FIRE_PROC_OTHER, "Cannot create the report of an owned process: ", path, ""); return Undef(); }
    fclose(f);
    fire_proc_ok();
    return newStrFromUtf8((const uint8_t*)path, strlen(path), list);
#else
    (void)list;
    fire_proc_fail(FIRE_PROC_NOT_SUPPORTED, "This platform cannot start processes.");
    return Undef();
#endif
}

/* the text of the report of an owned process ("" when there is none) */
static Value fire_proc_Tree(Value handle, OwnList* list) {
    FireProc* p = fire_proc_find(handle);
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    FILE* f;
    char* text = NULL;
    size_t len = 0, cap = 0;
    Value r;
    f = p != NULL && p->report != NULL ? fire_proc_openReport(p->report, "rb") : NULL;
    if (f != NULL) {
        char buf[4096];
        size_t got;
        while ((got = fread(buf, 1, sizeof buf, f)) > 0) {
            if (len + got > cap) {
                char* grown;
                cap = (len + got) * 2;
                grown = (char*)realloc(text, cap);
                if (grown == NULL) break;
                text = grown;
            }
            memcpy(text + len, buf, got);
            len += got;
        }
        fclose(f);
    }
    r = newStrFromUtf8((const uint8_t*)(text != NULL ? text : ""), text != NULL ? len : 0, list);
    free(text);
    return r;
#else
    (void)p;
    return newStrFromUtf8((const uint8_t*)"", 0, list);
#endif
}

/* ends the process `pid` when it still has `stamp` (0: not known - by its pid alone); 1 when it was ended */
static int fire_proc_endStamped(int64_t pid, uint64_t stamp) {
#if defined(FIRE_PROC_WIN32)
    HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, (DWORD)pid);
    FILETIME created, exited, kernel, user;
    int done = 0;
    if (h == NULL) return 0;
    /* (the handle holds the process: its pid cannot go to another one between the look and the end) */
    if (WaitForSingleObject(h, 0) == WAIT_TIMEOUT
        && (stamp == 0 || (GetProcessTimes(h, &created, &exited, &kernel, &user) && (((uint64_t)created.dwHighDateTime << 32) | created.dwLowDateTime) == stamp)))
        done = TerminateProcess(h, (UINT)-1) ? 1 : 0;
    CloseHandle(h);
    return done;
#elif defined(FIRE_PROC_POSIX)
    if (stamp != 0 && fire_proc_stamp(pid) != stamp) return 0;
    return kill((pid_t)pid, SIGKILL) == 0 ? 1 : 0;
#else
    (void)pid; (void)stamp;
    return 0;
#endif
}

/* how many processes of the report were ended (the last line first: the innermost), all but `except` */
static int fire_proc_killRecorded(const char* report, int64_t except) {
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    FILE* f;
    int64_t* pids = NULL;
    uint64_t* stamps = NULL;
    size_t count = 0, cap = 0, i;
    int ended = 0;
    char line[128];
    f = report != NULL ? fire_proc_openReport(report, "rb") : NULL;
    if (f == NULL) return 0;
    while (fgets(line, sizeof line, f) != NULL) {
        char* end = NULL;
        long long pid = strtoll(line, &end, 10);
        if (pid <= 1 || pid == except) continue;
        if (count == cap) {
            size_t c = cap ? cap * 2 : 16;
            int64_t* gp = (int64_t*)realloc(pids, sizeof(int64_t) * c);
            uint64_t* gs;
            if (gp == NULL) break;
            pids = gp;
            gs = (uint64_t*)realloc(stamps, sizeof(uint64_t) * c);
            if (gs == NULL) break;
            stamps = gs;
            cap = c;
        }
        pids[count] = (int64_t)pid;
        stamps[count] = end != NULL ? (uint64_t)strtoull(end, NULL, 10) : 0;
        count++;
    }
    fclose(f);
    for (i = count; i > 0; i--) {
        size_t k;
        int seen = 0;
        for (k = i; k < count; k++) if (pids[k] == pids[i - 1]) seen = 1;   /* (a pid twice: a VM that started a variant of itself) */
        if (!seen) ended += fire_proc_endStamped(pids[i - 1], stamps[i - 1]);
    }
    free(pids); free(stamps);
    return ended;
#else
    (void)report; (void)except;
    return 0;
#endif
}

#if defined(__linux__) && defined(FIRE_PROC_POSIX)
#include <dirent.h>
/* The children of `parent` as /proc has them now, added to the list (pid and start time; one that is in the list already is not added again).
 * What a program that is no fire program started - a shell script its tools, a compiler driver its compiler - is in no report: only its parent
 * names it. */
typedef struct { int64_t* pids; uint64_t* stamps; size_t count, cap; } FireProcKin;

static void fire_proc_children(int64_t parent, FireProcKin* kin) {
    DIR* d = opendir("/proc");
    struct dirent* e;
    if (d == NULL) return;
    while ((e = readdir(d)) != NULL) {
        char path[64], buf[1024];
        char* close;
        FILE* f;
        size_t n, i;
        long long pid, ppid = 0;
        int known = 0;
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        pid = atoll(e->d_name);
        snprintf(path, sizeof path, "/proc/%lld/stat", pid);
        f = fopen(path, "r");
        if (f == NULL) continue;
        n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[n] = 0;
        close = strrchr(buf, ')');   /* ("pid (name) state ppid ...": the name may hold anything) */
        if (close == NULL || sscanf(close + 1, " %*c %lld", &ppid) != 1 || ppid != (long long)parent) continue;
        for (i = 0; i < kin->count; i++) if (kin->pids[i] == (int64_t)pid) known = 1;
        if (known) continue;
        if (kin->count == kin->cap) {
            size_t c = kin->cap ? kin->cap * 2 : 16;
            int64_t* gp = (int64_t*)realloc(kin->pids, sizeof(int64_t) * c);
            uint64_t* gs;
            if (gp == NULL) break;
            kin->pids = gp;
            gs = (uint64_t*)realloc(kin->stamps, sizeof(uint64_t) * c);
            if (gs == NULL) break;
            kin->stamps = gs;
            kin->cap = c;
        }
        kin->pids[kin->count] = (int64_t)pid;
        kin->stamps[kin->count] = fire_proc_stamp((int64_t)pid);
        kin->count++;
    }
    closedir(d);
}
#endif

/* the process and everything it started: what its report names - the recorded ones (again while some end: one may have started another in
 * between) -, the process, and what started in the meantime; on Linux also what /proc knows as its children and theirs (a tool that is no fire
 * program records nothing: a script and the tools it started, a compiler driver and its compiler - a child that stays would keep the pipes of the
 * process open, and its reader would wait for ever). A child is looked up before its parent is ended (afterwards nothing names it any more) and
 * ended only while it still has the start time that was read: a pid that went to another process is left alone. */
static int fire_proc_killTree(FireProc* p) {
    int round;
#if defined(__linux__) && defined(FIRE_PROC_POSIX)
    FireProcKin kin = { NULL, NULL, 0, 0 };
    size_t at;
    if (!fire_proc_poll(p)) fire_proc_children((int64_t)p->pid, &kin);
#endif
    if (p->report != NULL) for (round = 0; round < 3; round++) if (fire_proc_killRecorded(p->report, (int64_t)p->pid) == 0) break;
    if (!fire_proc_poll(p)) {
#if defined(FIRE_PROC_POSIX)
        if (kill(p->pid, SIGKILL) != 0 && errno != ESRCH) {
#if defined(__linux__)
            free(kin.pids); free(kin.stamps);
#endif
            return 0;
        }
#elif defined(FIRE_PROC_WIN32)
        if (!TerminateProcess(p->process, (UINT)-1) && !fire_proc_poll(p)) return 0;
#endif
    }
#if defined(__linux__) && defined(FIRE_PROC_POSIX)
    /* (the list grows while it is walked: the children of a child are read before it is ended) */
    for (at = 0; at < kin.count; at++) {
        if (kin.stamps[at] == 0 || fire_proc_stamp(kin.pids[at]) != kin.stamps[at]) continue;
        fire_proc_children(kin.pids[at], &kin);
        fire_proc_endStamped(kin.pids[at], kin.stamps[at]);
    }
    free(kin.pids); free(kin.stamps);
#endif
    if (p->report != NULL) fire_proc_killRecorded(p->report, (int64_t)p->pid);
    return 1;
}

/* Own(handle, report): the process was started Owned with this report (NewReport) */
static Value fire_proc_Own(Value handle, Value report) {
    FireProc* p = fire_proc_find(handle);
    if (p == NULL) return Bool(false);
    if (report.kind != K_String) return Bool(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The report must be a string.") == 0);
    free(p->report);
    p->report = fire_proc_utf8(report);
    fire_proc_ok();
    return Bool(p->report != NULL);
}

/* KillTree(handle): the process and what it started (Owned: by its report; else as Kill). false on an error. */
static Value fire_proc_KillTree(Value handle) {
    FireProc* p = fire_proc_find(handle);
    if (p == NULL) return Bool(false);
    if (!fire_proc_killTree(p)) { fire_proc_fail(FIRE_PROC_OTHER, "Could not end the process."); return Bool(false); }
    fire_proc_ok();
    return Bool(true);
}

/* KillOwned(): every owned process of this program that still runs, with its tree -> how many */
static Value fire_proc_KillOwned(void) {
    size_t i;
    int n = 0;
    for (i = 0; i < g_procCount; i++) {
        FireProc* p = g_procTable[i];
        if (p != NULL && p->report != NULL && !fire_proc_poll(p) && fire_proc_killTree(p)) n++;
    }
    fire_proc_ok();
    return Int(n);
}

static int fire_proc_removeReport(const char* utf8) {
#if defined(FIRE_PROC_WIN32)
    wchar_t* w = fire_proc_wide(utf8);
    int ok = w != NULL && _wremove(w) == 0;
    free(w);
    return ok;
#elif defined(FIRE_PROC_POSIX)
    return remove(utf8) == 0;
#else
    (void)utf8;
    return 0;
#endif
}

/* DropReport(path): a report that no process got (its start failed) */
static Value fire_proc_DropReport(Value path) {
    char* p8;
    int ok;
    if (path.kind != K_String) return Bool(false);
    p8 = fire_proc_utf8(path);
    if (p8 == NULL) return Bool(false);
    ok = fire_proc_removeReport(p8);
    free(p8);
    return Bool(ok != 0);
}

/* whether the process `pid` runs (not one that has ended and waits for its parent - a zombie) */
static Value fire_proc_Alive(Value pid) {
    if (pid.kind != K_Int || pid.i <= 0) return Bool(false);
#if defined(FIRE_PROC_WIN32)
    {
        HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid.i);
        int alive;
        if (h == NULL) return Bool(GetLastError() == ERROR_ACCESS_DENIED);
        alive = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
        CloseHandle(h);
        return Bool(alive != 0);
    }
#elif defined(FIRE_PROC_POSIX)
    if (kill((pid_t)pid.i, 0) != 0 && errno != EPERM) return Bool(false);
#if defined(__linux__)
    {
        char path[64], buf[512];
        FILE* f;
        size_t n;
        char* p;
        snprintf(path, sizeof path, "/proc/%lld/stat", (long long)pid.i);
        f = fopen(path, "r");
        if (f == NULL) return Bool(false);
        n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[n] = 0;
        p = strrchr(buf, ')');
        if (p != NULL && p[1] == ' ' && (p[2] == 'Z' || p[2] == 'X')) return Bool(false);
    }
#endif
    return Bool(true);
#else
    return Bool(false);
#endif
}

static Value fire_proc_Id(Value handle) {
    FireProc* p = fire_proc_find(handle);
    if (p == NULL) return Int(-1);
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    return Int((int64_t)p->pid);
#else
    return Int(-1);
#endif
}

/* 1 when it has ended, 0 while it runs, -1 on an error. */
static Value fire_proc_Poll(Value handle) {
    FireProc* p = fire_proc_find(handle);
    if (p == NULL) return Int(-1);
    return Int(fire_proc_poll(p) ? 1 : 0);
}

static Value fire_proc_ExitCode(Value handle) {
    FireProc* p = fire_proc_find(handle);
    if (p == NULL) return Undef();
    if (!fire_proc_poll(p)) { fire_proc_fail(FIRE_PROC_NOT_EXITED, "The process has not ended yet."); return Undef(); }
    return Int(p->code);
}

/* Read(handle, 1 output / 2 error, buffer, offset, count) -> bytes read, 0 at the end, -3 when nothing is there now, -1 on an error. */
static Value fire_proc_Read(Value handle, Value which, Value buffer, Value offset, Value count) {
    FireProc* p = fire_proc_find(handle);
    Buf* b;
    if (p == NULL) return Int(-1);
    if ((b = bufferArg(buffer, "Process.Read")) == NULL) return Undef();
    if (offset.kind != K_Int || count.kind != K_Int) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "Read needs a buffer, an offset and a count."));
    if (offset.i < 0 || count.i < 0 || count.i > (int64_t)b->length - offset.i) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "Offset and count lie outside the buffer."));
    if (count.i == 0) return Int(0);
#if defined(FIRE_PROC_POSIX)
    {
        int fd = which.kind == K_Int && which.i == 2 ? p->err : p->out;
        ssize_t n;
        if (fd < 0) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "That output of the process is not redirected."));
        n = read(fd, b->data + offset.i, (size_t)bytesStep(count.i));
        if (n > 0) return Int((int64_t)n);
        if (n == 0) return Int(0);
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return Int(FIRE_PROC_WOULD_BLOCK);
        return Int(fire_proc_fail2(FIRE_PROC_OTHER, "Could not read from the process: ", strerror(errno), ""));
    }
#elif defined(FIRE_PROC_WIN32)
    {
        HANDLE h = which.kind == K_Int && which.i == 2 ? p->err : p->out;
        DWORD got = 0, e;
        char why[160];
        if (h == NULL) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "That output of the process is not redirected."));
        if (ReadFile(h, b->data + offset.i, (DWORD)bytesStep(count.i), &got, NULL)) {
            if (got > 0) return Int((int64_t)got);
            e = ERROR_NO_DATA;
        } else e = GetLastError();
        if (e == ERROR_NO_DATA) {
            /* nothing there now: when the process has ended and its pipe is empty, that is the end - a write end still open somewhere else (a handle a
             * grandchild inherited, a pipe Wine keeps) must not keep Process.Run reading for ever */
            DWORD avail = 0;
            if (fire_proc_poll(p) && (!PeekNamedPipe(h, NULL, 0, NULL, &avail, NULL) || avail == 0)) return Int(0);
            return Int(FIRE_PROC_WOULD_BLOCK);
        }
        if (e == ERROR_BROKEN_PIPE || e == ERROR_HANDLE_EOF) return Int(0);
        fire_proc_errorText(why, sizeof why);
        return Int(fire_proc_fail2(FIRE_PROC_OTHER, "Could not read from the process: ", why, ""));
    }
#else
    (void)which;
    return Int(fire_proc_fail(FIRE_PROC_NOT_SUPPORTED, "This platform cannot start processes."));
#endif
}

/* Write(handle, buffer, offset, count) -> bytes written (what fits into the pipe now; 0 when it is full), -1 on an error. */
static Value fire_proc_Write(Value handle, Value buffer, Value offset, Value count) {
    FireProc* p = fire_proc_find(handle);
    FireBytes b;
    if (p == NULL) return Int(-1);
    if (!bytesArg(buffer, "Process.Write", &b)) return Undef();
    if (offset.kind != K_Int || count.kind != K_Int) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "Write needs a buffer, an offset and a count."));
    if (offset.i < 0 || count.i < 0 || count.i > (int64_t)b.length - offset.i) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "Offset and count lie outside the buffer."));
#if defined(FIRE_PROC_POSIX)
    {
        ssize_t n;
        if (p->in < 0) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The input of the process is not redirected (or already closed)."));
        if (count.i == 0) return Int(0);
        n = write(p->in, b.data + offset.i, (size_t)bytesStep(count.i));
        if (n >= 0) return Int((int64_t)n);
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return Int(0);
        if (errno == EPIPE) return Int(fire_proc_fail(FIRE_PROC_OTHER, "The process does not read its input any more."));
        return Int(fire_proc_fail2(FIRE_PROC_OTHER, "Could not write to the process: ", strerror(errno), ""));
    }
#elif defined(FIRE_PROC_WIN32)
    {
        DWORD put = 0, e;
        char why[160];
        if (p->in == NULL) return Int(fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The input of the process is not redirected (or already closed)."));
        if (count.i == 0) return Int(0);
        if (WriteFile(p->in, b.data + offset.i, (DWORD)bytesStep(count.i), &put, NULL)) return Int((int64_t)put);
        e = GetLastError();
        if (e == ERROR_NO_DATA || e == ERROR_BROKEN_PIPE) return Int(fire_proc_fail(FIRE_PROC_OTHER, "The process does not read its input any more."));
        fire_proc_errorText(why, sizeof why);
        return Int(fire_proc_fail2(FIRE_PROC_OTHER, "Could not write to the process: ", why, ""));
    }
#else
    return Int(fire_proc_fail(FIRE_PROC_NOT_SUPPORTED, "This platform cannot start processes."));
#endif
}

/* Closes the input of the process (it reads the end of it). */
static Value fire_proc_CloseInput(Value handle) {
    FireProc* p = fire_proc_find(handle);
    if (p == NULL) return Bool(false);
#if defined(FIRE_PROC_POSIX)
    if (p->in >= 0) { close(p->in); p->in = -1; }
#elif defined(FIRE_PROC_WIN32)
    if (p->in) { CloseHandle(p->in); p->in = NULL; }
#endif
    fire_proc_ok();
    return Bool(true);
}

/* Ends the process at once (SIGKILL; TerminateProcess). false on an error; a process that has already ended is fine. */
static Value fire_proc_Kill(Value handle) {
    FireProc* p = fire_proc_find(handle);
    if (p == NULL) return Bool(false);
    if (fire_proc_poll(p)) { fire_proc_ok(); return Bool(true); }
#if defined(FIRE_PROC_POSIX)
    if (kill(p->pid, SIGKILL) != 0 && errno != ESRCH) { fire_proc_fail2(FIRE_PROC_OTHER, "Could not end the process: ", strerror(errno), ""); return Bool(false); }
#elif defined(FIRE_PROC_WIN32)
    if (!TerminateProcess(p->process, (UINT)-1) && !fire_proc_poll(p)) {
        char why[160];
        fire_proc_errorText(why, sizeof why);
        fire_proc_fail2(FIRE_PROC_OTHER, "Could not end the process: ", why, "");
        return Bool(false);
    }
#endif
    fire_proc_ok();
    return Bool(true);
}

/* Releases the handle and the pipes (the process itself goes on if it still runs). */
static Value fire_proc_Close(Value handle) {
    FireProc* p = fire_proc_find(handle);
    if (p == NULL) return Bool(false);
    g_procTable[handle.i] = NULL;
    fire_proc_destroy(p);
    fire_proc_ok();
    return Bool(true);
}

/* ---- the natives of elevated processes --------------------------------------------------------------------------------------------------------- */
static Value fire_proc_IsElevated(void) { return Bool(fire_proc_isElevated() != 0); }

/* Which(name, path or undefined) -> the path of the program, undefined when there is none */
static Value fire_proc_Which(Value name, Value path, OwnList* list) {
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    char* n;
    char* p = NULL;
    char* found;
    Value result;
    if (name.kind != K_String) return Undef();
    n = fire_proc_utf8(name);
    if (path.kind == K_String) p = fire_proc_utf8(path);
    found = n != NULL && (path.kind != K_String || p != NULL) ? fire_proc_which(n, path.kind == K_String ? p : NULL) : NULL;
    free(n); free(p);
    if (found == NULL) return Undef();
    result = newStrFromUtf8((const uint8_t*)found, strlen(found), list);
    free(found);
    return result;
#else
    (void)name; (void)path; (void)list;
    return Undef();
#endif
}

/* the arguments of the two natives below as UTF-8; false (and the error) when one is not what it must be */
typedef struct FireElevArgs { char* method; char* tool; char* file; char* cwd; char** args; uint32_t argc; } FireElevArgs;
static void fire_proc_elevFree(FireElevArgs* a) { free(a->method); free(a->tool); free(a->file); free(a->cwd); fire_proc_freeStrings(a->args); }
static int fire_proc_elevArgs(FireElevArgs* a, Value method, Value tool, Value file, Value args, Value cwd) {
    int ok;
    memset(a, 0, sizeof *a);
    if (method.kind != K_String) { fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The way to start elevated is missing."); return 0; }
    if (file.kind != K_String || strOf(file)->length == 0) { fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The program to start is missing."); return 0; }
    if (cwd.kind != K_Undefined && cwd.kind != K_String) { fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The working directory must be a string."); return 0; }
    if (tool.kind != K_Undefined && tool.kind != K_String) { fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The tool must be a string."); return 0; }
    a->args = fire_proc_strings(args, &a->argc, &ok);
    if (!ok) { fire_proc_elevFree(a); fire_proc_fail(FIRE_PROC_INVALID_ARGUMENT, "The arguments must be strings."); return 0; }
    a->method = fire_proc_utf8(method);
    a->file = fire_proc_utf8(file);
    if (tool.kind == K_String) a->tool = fire_proc_utf8(tool);
    if (cwd.kind == K_String) a->cwd = fire_proc_utf8(cwd);
    if (a->method == NULL || a->file == NULL || (tool.kind == K_String && a->tool == NULL) || (cwd.kind == K_String && a->cwd == NULL)) {
        fire_proc_elevFree(a);
        fire_proc_fail(FIRE_PROC_OTHER, "Out of memory.");
        return 0;
    }
    return 1;
}

/* ElevatedCommand(method, tool, file, args, cwd, flags) -> the words that StartElevated runs (string[]), undefined on an error - for tests and to show the
 * user what will run. `file` is taken as it is (not looked up). */
static Value fire_proc_ElevatedCommand(Value method, Value tool, Value file, Value args, Value cwd, Value flags, OwnList* list) {
    FireElevArgs a;
    char** words;
    uint32_t count = 0, i;
    Arr* out;
    if (!fire_proc_elevArgs(&a, method, tool, file, args, cwd)) return Undef();
    words = fire_proc_elevatedArgv(a.method, a.tool, a.file, a.args, a.argc, a.cwd, flags.kind == K_Int ? (int)flags.i : 0, &count);
    fire_proc_elevFree(&a);
    if (words == NULL) return Undef();
    out = allocArr(count, list);
    for (i = 0; i < count; i++) {
        arrItems(out)[i] = newStrFromUtf8((const uint8_t*)words[i], strlen(words[i]), list);
        retain(arrItems(out)[i]);
    }
    fire_proc_freeStrings(words);
    fire_proc_ok();
    return ArrV(out);
}

/* StartElevated(method, tool, file, args, cwd, flags) -> a handle, -1 on an error (ElevationUnavailable, ElevationDenied for UAC; pkexec reports a
 * declined question by its exit code, 126/127). `method`: "pkexec", "sudo", "osascript" (POSIX, `tool` its path) or "runas" (Windows). */
static Value fire_proc_StartElevated(Value method, Value tool, Value file, Value args, Value cwd, Value flags) {
#if defined(FIRE_PROC_POSIX) || defined(FIRE_PROC_WIN32)
    FireElevArgs a;
    char** words;
    uint32_t count = 0;
    int64_t h = -1;
    int f = flags.kind == K_Int ? (int)flags.i : 0;
    if (!fire_proc_elevArgs(&a, method, tool, file, args, cwd)) return Int(-1);
#if defined(FIRE_PROC_POSIX)
    fire_proc_reapOrphans();
    if (strcmp(a.method, "pkexec") != 0 && strcmp(a.method, "sudo") != 0 && strcmp(a.method, "osascript") != 0) {
        h = fire_proc_fail2(FIRE_PROC_ELEVATION_UNAVAILABLE, "'", a.method, "' cannot start a process elevated on this system.");
    } else {
        /* the program as a full path: the tools give it a PATH (and a folder) of their own */
        char* found = fire_proc_which(a.file, NULL);
        char* full = NULL;
        struct stat s;
        if (found == NULL) h = fire_proc_fail2(FIRE_PROC_FILE_NOT_FOUND, "Could not start '", a.file, "': No such file or directory");
        else if (found[0] != '/' && (full = realpath(found, NULL)) == NULL) h = fire_proc_fail2(FIRE_PROC_FILE_NOT_FOUND, "Could not start '", a.file, "': No such file or directory");
        else if (a.cwd != NULL && (stat(a.cwd, &s) != 0 || !S_ISDIR(s.st_mode))) h = fire_proc_fail2(FIRE_PROC_DIRECTORY_NOT_FOUND, "The working directory cannot be used: '", a.cwd, "' is not a folder.");
        else {
            words = fire_proc_elevatedArgv(a.method, a.tool, full != NULL ? full : found, a.args, a.argc, a.cwd, f, &count);
            if (words != NULL) {
                /* (the folder is changed by the elevated side, the environment is the one of the tool: neither is passed on here) */
                h = fire_proc_start(words[0], words + 1, count - 1, NULL, NULL, 0, f & (FIRE_PROC_REDIRECT_INPUT | FIRE_PROC_REDIRECT_OUTPUT | FIRE_PROC_REDIRECT_ERROR | FIRE_PROC_MERGE_ERROR));
                fire_proc_freeStrings(words);
            }
        }
        free(found); free(full);
    }
#else
    (void)f;   /* (runas: no pipes) */
    if (strcmp(a.method, "runas") != 0) {
        h = fire_proc_fail2(FIRE_PROC_ELEVATION_UNAVAILABLE, "'", a.method, "' cannot start a process elevated on Windows (only runas).");
    } else {
        words = fire_proc_elevatedArgv("runas", NULL, a.file, a.args, a.argc, NULL, 0, &count);
        if (words != NULL) {
            h = fire_proc_startRunas(words[0], words[1], a.cwd);
            fire_proc_freeStrings(words);
        }
    }
#endif
    fire_proc_elevFree(&a);
    if (h >= 0) fire_proc_ok();
    return Int(h);
#else
    (void)method; (void)tool; (void)file; (void)args; (void)cwd; (void)flags;
    return Int(fire_proc_fail(FIRE_PROC_NOT_SUPPORTED, "This platform cannot start processes."));
#endif
}

#endif
