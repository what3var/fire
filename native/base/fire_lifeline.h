/* native/base: the lifeline of a process that an owner started - forge and the VM fire end with the program that owns them (spark, docs/tools/spark.md
 * "Process ownership"), also when that program crashes or is killed and cannot end them itself.
 *
 *   FIRE_OWNER_PID=<pid>          the owner (Process.Start with ProcessOptions.Owned sets it: the pid of the starting program). fireLifelineStart starts
 *                                 one watcher thread that BLOCKS until that process has ended - Windows: OpenProcess(SYNCHRONIZE) + WaitForSingleObject;
 *                                 Linux: pidfd_open + poll; macOS (and the BSDs): kqueue EVFILT_PROC NOTE_EXIT; another POSIX system, or a kernel without
 *                                 pidfd: kill(pid, 0) every 250 ms (a sleeping thread, never the interpreter loop). Then it ends what the owner's tree
 *                                 recorded (below) and this process (exit code 143, as an end by SIGTERM). An owner that is gone already when the
 *                                 watch begins ends the process at once. Without the variable nothing happens (programs started outside spark).
 *   FIRE_PROCESS_REPORT=<files>   the record of the tree of an owned process (Process.KillTree): files separated by ';' (Windows) or ':' (POSIX), the
 *                                 innermost first. Every VM writes "<pid> <stamp>" of itself into each of them when it starts (fireReportSelf), the
 *                                 process library writes the line of every process a fire program starts (fire_bridge_process.h); the stamp is the
 *                                 start time of the process (Windows: the creation FILETIME; Linux: field 22 of /proc/<pid>/stat; macOS: pbi_start)
 *                                 so that a pid the system has given to another process since is never ended.
 *
 * The same rules (the stamp, the lines, ending by them) are in packages/process/native/fire_bridge_process.h, which is built apart from this file.
 * Header-only, static functions: the file that has main includes it (native/vm/fire.c, native/forge/forge.c - not libforge, a library has no owner). */
#ifndef FIRE_LIFELINE_H
#define FIRE_LIFELINE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__unix__) || defined(__APPLE__)
#define FIRE_LIFELINE_POSIX 1
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#if defined(__linux__)
#include <poll.h>
#include <sys/syscall.h>
#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434   /* (the same number on every architecture, Linux 5.3) */
#endif
long syscall(long number, ...);   /* (declared by unistd.h only with _GNU_SOURCE/_DEFAULT_SOURCE, which the including file may not have set) */
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__) || defined(__DragonFly__)
#define FIRE_LIFELINE_KQUEUE 1
#include <sys/event.h>
#if defined(__APPLE__)
#include <libproc.h>
#endif
#endif
#endif

#if defined(_WIN32) || defined(FIRE_LIFELINE_POSIX)

/* the start time of the process `pid` (0: not known) - what a line of a report holds next to the pid */
static uint64_t fireLifelineStamp(long pid) {
#if defined(_WIN32)
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    FILETIME created, exited, kernel, user;
    uint64_t t = 0;
    if (h == NULL) return 0;
    if (GetProcessTimes(h, &created, &exited, &kernel, &user)) t = ((uint64_t)created.dwHighDateTime << 32) | created.dwLowDateTime;
    CloseHandle(h);
    return t;
#elif defined(__linux__)
    char path[64], buf[1024];
    FILE* f;
    size_t n;
    char* p;
    int field;
    snprintf(path, sizeof path, "/proc/%ld/stat", pid);
    f = fopen(path, "r");
    if (f == NULL) return 0;
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    p = strrchr(buf, ')');   /* (the name of the program may hold spaces and parentheses: the fields follow the last ')') */
    if (p == NULL) return 0;
    p++;
    for (field = 3; field <= 22 && *p; field++) {
        while (*p == ' ') p++;
        if (field == 22) return (uint64_t)strtoull(p, NULL, 10);
        while (*p && *p != ' ') p++;
    }
    return 0;
#elif defined(__APPLE__)
    struct proc_bsdinfo bi;
    if (proc_pidinfo((int)pid, PROC_PIDTBSDINFO, 0, &bi, (int)sizeof bi) != (int)sizeof bi) return 0;
    return (uint64_t)bi.pbi_start_tvsec * 1000000u + (uint64_t)bi.pbi_start_tvusec;
#else
    (void)pid;
    return 0;
#endif
}

static long fireLifelineSelf(void) {
#if defined(_WIN32)
    return (long)GetCurrentProcessId();
#else
    return (long)getpid();
#endif
}

/* calls `each(path)` for every file of FIRE_PROCESS_REPORT (Windows: the wide text of the variable, so that a folder with any letters works) - only an
 * entry that is an absolute path without control characters (fireLifelineTrusted): an empty, relative or garbled one is never opened (it would land in
 * the working folder; packages/process/native/fire_bridge_process.h fire_proc_trustedReport has the same rule) */
#if defined(_WIN32)
static int fireLifelineTrusted(const wchar_t* p) {
    size_t i, n = wcslen(p);
    if (n < 3 || n >= 4096) return 0;
    for (i = 0; i < n; i++) if (p[i] < 0x20 || p[i] == 0x7f) return 0;
    if (((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) && p[1] == L':' && (p[2] == L'\\' || p[2] == L'/')) return 1;
    return (p[0] == L'\\' || p[0] == L'/') && (p[1] == L'\\' || p[1] == L'/') && p[2] != L'\\' && p[2] != L'/';   /* (\\server\share\...) */
}
static void fireLifelineEachReport(void (*each)(const wchar_t* path, void* ctx), void* ctx) {
    wchar_t list[8192];
    DWORD n = GetEnvironmentVariableW(L"FIRE_PROCESS_REPORT", list, (DWORD)(sizeof list / sizeof list[0]));
    wchar_t* p = list;
    if (n == 0 || n >= sizeof list / sizeof list[0]) return;
    while (*p) {
        wchar_t* end = wcschr(p, L';');
        if (end != NULL) *end = 0;
        if (fireLifelineTrusted(p)) each(p, ctx);
        if (end == NULL) break;
        p = end + 1;
    }
}
#else
static int fireLifelineTrusted(const char* p) {
    size_t i, n = strlen(p);
    if (n == 0 || n >= 4096 || p[0] != '/') return 0;
    for (i = 0; i < n; i++) if ((unsigned char)p[i] < 0x20 || p[i] == 0x7f) return 0;
    return 1;
}
static void fireLifelineEachReport(void (*each)(const char* path, void* ctx), void* ctx) {
    const char* v = getenv("FIRE_PROCESS_REPORT");
    char* list;
    char* p;
    if (v == NULL || *v == 0) return;
    list = strdup(v);
    if (list == NULL) return;
    p = list;
    while (*p) {
        char* end = strchr(p, ':');
        if (end != NULL) *end = 0;
        if (fireLifelineTrusted(p)) each(p, ctx);
        if (end == NULL) break;
        p = end + 1;
    }
    free(list);
}
#endif

#if defined(_WIN32)
static void fireLifelineAppend(const wchar_t* path, void* ctx) {
    FILE* f = _wfopen(path, L"ab");
#else
static void fireLifelineAppend(const char* path, void* ctx) {
    FILE* f = fopen(path, "ab");
#endif
    if (f == NULL) return;
    fputs((const char*)ctx, f);
    fclose(f);
}

/* This process into the reports of FIRE_PROCESS_REPORT (the VM when it starts: also the one forge started, which no process library saw). */
#if defined(__GNUC__)
__attribute__((unused))   /* (forge, which includes this too, starts the VM and does not report itself) */
#endif
static void fireReportSelf(void) {
    char line[64];
    long self = fireLifelineSelf();
    snprintf(line, sizeof line, "%ld %llu\n", self, (unsigned long long)fireLifelineStamp(self));
    fireLifelineEachReport(fireLifelineAppend, line);
}

/* ends the process `pid` when it still is the one with `stamp` (0 in the line: not known - ended by its pid alone) */
static void fireLifelineEnd(long pid, uint64_t stamp) {
#if defined(_WIN32)
    HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    FILETIME created, exited, kernel, user;
    if (h == NULL) return;
    /* (the handle holds the process: its pid cannot go to another one between the look and the end) */
    if (stamp == 0 || (GetProcessTimes(h, &created, &exited, &kernel, &user) && (((uint64_t)created.dwHighDateTime << 32) | created.dwLowDateTime) == stamp)) TerminateProcess(h, 143);
    CloseHandle(h);
#else
    if (stamp != 0 && fireLifelineStamp(pid) != stamp) return;
    kill((pid_t)pid, SIGKILL);
#endif
}

#if defined(_WIN32)
static void fireLifelineEndRecorded(const wchar_t* path, void* ctx) {
    FILE* f = _wfopen(path, L"rb");
#else
static void fireLifelineEndRecorded(const char* path, void* ctx) {
    FILE* f = fopen(path, "rb");
#endif
    char line[128];
    long self = *(const long*)ctx;
    if (f == NULL) return;
    while (fgets(line, sizeof line, f) != NULL) {
        char* end = NULL;
        long pid = strtol(line, &end, 10);
        uint64_t stamp = end != NULL ? (uint64_t)strtoull(end, NULL, 10) : 0;
        if (pid > 1 && pid != self) fireLifelineEnd(pid, stamp);
    }
    fclose(f);
}

/* the owner has gone: what its tree recorded ends (the children of the program that are no fire processes too), then this process */
static void fireLifelineFire(void) {
    long self = fireLifelineSelf();
    fireLifelineEachReport(fireLifelineEndRecorded, &self);
#if defined(_WIN32)
    TerminateProcess(GetCurrentProcess(), 143);
#else
    _exit(143);
#endif
}

#if defined(_WIN32)
static DWORD WINAPI fireLifelineWatch(LPVOID arg) {
    WaitForSingleObject((HANDLE)arg, INFINITE);
    fireLifelineFire();
    return 0;
}
#else
static long g_fireLifelineOwner;
static int g_fireLifelineFd = -1;   /* the pidfd (Linux) or the kqueue (macOS, BSD); -1: kill(pid, 0) */
static void* fireLifelineWatch(void* arg) {
    (void)arg;
#if defined(__linux__)
    if (g_fireLifelineFd >= 0) {
        struct pollfd pfd;
        pfd.fd = g_fireLifelineFd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        while (poll(&pfd, 1, -1) < 0 && errno == EINTR) { }
        fireLifelineFire();
    }
#elif defined(FIRE_LIFELINE_KQUEUE)
    if (g_fireLifelineFd >= 0) {
        struct kevent ev;
        int n;
        do n = kevent(g_fireLifelineFd, NULL, 0, &ev, 1, NULL); while (n < 0 && errno == EINTR);
        fireLifelineFire();
    }
#endif
    for (;;) {
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 250000000L;
        nanosleep(&ts, NULL);
        if (kill((pid_t)g_fireLifelineOwner, 0) != 0 && errno == ESRCH) fireLifelineFire();
    }
    return NULL;
}
#endif

/* FIRE_OWNER_PID: the watcher thread (see above). Called first thing in main. */
static void fireLifelineStart(void) {
    const char* v = getenv("FIRE_OWNER_PID");
    char* end = NULL;
    long owner;
    if (v == NULL || *v == 0) return;
    owner = strtol(v, &end, 10);
    if (end == v || *end != 0 || owner <= 1 || owner == fireLifelineSelf()) return;
#if defined(_WIN32)
    {
        HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)owner);
        HANDLE t;
        if (h == NULL) {
            if (GetLastError() == ERROR_INVALID_PARAMETER) fireLifelineFire();   /* (no such process: the owner is gone already) */
            return;
        }
        t = CreateThread(NULL, 64 * 1024, fireLifelineWatch, h, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (t != NULL) CloseHandle(t);
        else CloseHandle(h);
    }
#else
    {
        pthread_t t;
        pthread_attr_t attr;
        sigset_t all, old;
        g_fireLifelineOwner = owner;
#if defined(__linux__)
        g_fireLifelineFd = (int)syscall(SYS_pidfd_open, (pid_t)owner, 0);
        if (g_fireLifelineFd < 0 && errno == ESRCH) fireLifelineFire();
#elif defined(FIRE_LIFELINE_KQUEUE)
        g_fireLifelineFd = kqueue();
        if (g_fireLifelineFd >= 0) {
            struct kevent ev;
            EV_SET(&ev, (uintptr_t)owner, EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, NULL);
            if (kevent(g_fireLifelineFd, &ev, 1, NULL, 0, NULL) < 0) {
                if (errno == ESRCH) fireLifelineFire();
                close(g_fireLifelineFd);
                g_fireLifelineFd = -1;
            }
        }
#endif
        if (g_fireLifelineFd < 0 && kill((pid_t)owner, 0) != 0 && errno == ESRCH) fireLifelineFire();
        /* (the watcher takes no signal: they stay with the threads of the program) */
        sigfillset(&all);
        pthread_sigmask(SIG_SETMASK, &all, &old);
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&attr, 64 * 1024);
        pthread_create(&t, &attr, fireLifelineWatch, NULL);
        pthread_attr_destroy(&attr);
        pthread_sigmask(SIG_SETMASK, &old, NULL);
    }
#endif
}

#else
static void fireLifelineStart(void) { }
static void fireReportSelf(void) { }
#endif

#endif
