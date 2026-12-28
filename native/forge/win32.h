/* native/forge/win32.h - forge-c with Windows as its host (docs/spec/FORGE_C.md "Windows als Host"): what the builder, the projects and the rest
 * of the command line take from POSIX, in terms of Win32 and the C runtime - the folders (opendir), the files (stat, mkdir, realpath, flock), the threads
 * (pthread_create, a mutex), the time, the environment, and the programs a build runs (fwRun: CreateProcess with the output of the program read through pipes).
 * MinGW (x86_64-w64-mingw32-gcc) and MSVC: no header of POSIX is needed (MinGW's unistd.h, dirent.h and winpthreads are not used), nothing GNU-only.
 * The paths are UTF-8 with '/' inside forge-c (fwSlashes), and so are the arguments and the environment: the system gets and gives them through its wide functions, whatever
 * the code page of the machine is. fopen, stat, getenv and the like mean the functions of this file below its middle. */
#ifndef FORGE_WIN32_H
#define FORGE_WIN32_H
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <io.h>
#include <direct.h>
#include <process.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/utime.h>
/* (the names of windows.h that are names of forge-c as well: one translation unit) */
#undef near
#undef far
#undef RegisterClass
#undef GetObject
#undef CopyFile
#undef DeleteFile
#undef MoveFile
#undef CreateFile
#undef GetMessage
#undef SendMessage
#undef PostMessage
#undef DrawText
#undef CreateWindow
#undef LoadLibrary
#undef GetClassName
#undef interface

#ifdef _MSC_VER
typedef intptr_t ssize_t;
typedef int pid_t;
#pragma warning(disable: 4996)   /* (the POSIX names of the C runtime: open, close, getcwd, ...) */
#define strncasecmp _strnicmp
#define strcasecmp _stricmp
#endif
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif
#ifndef S_IXUSR
#define S_IXUSR 0
#define S_IXGRP 0
#define S_IXOTH 0
#endif
#ifndef X_OK
#define X_OK 0   /* (Windows knows no execute bit: there is the file) */
#endif

/* '\' -> '/' in place (the paths of the system as forge-c keeps them) */
static char* fwSlashes(char* p) { char* q; for (q = p; q && *q; q++) if (*q == '\\') *q = '/'; return p; }

/* ---- UTF-8 and the texts of the system ---- */
/* (malloc'd; the halves of a surrogate pair of forge's own strings - three bytes each - too. What is no UTF-8 is U+FFFD: a file of that name is not found) */
static wchar_t* fwWide(const char* s) {
    const unsigned char* p = (const unsigned char*)s;
    wchar_t* r = s ? (wchar_t*)malloc((strlen(s) + 1) * sizeof(wchar_t)) : NULL;
    size_t n = 0;
    if (!r) return NULL;
    while (*p) {
        if (p[0] < 0x80) r[n++] = *p++;
        else if (p[0] >= 0xC2 && p[0] < 0xE0 && (p[1] & 0xC0) == 0x80) { r[n++] = (wchar_t)((p[0] & 0x1F) << 6 | (p[1] & 0x3F)); p += 2; }
        else if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[0] != 0xE0 || p[1] >= 0xA0)) {
            r[n++] = (wchar_t)((p[0] & 0x0F) << 12 | (p[1] & 0x3F) << 6 | (p[2] & 0x3F)); p += 3;
        } else if (p[0] >= 0xF0 && p[0] < 0xF5 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
            uint32_t u = ((uint32_t)(p[0] & 7) << 18 | (uint32_t)(p[1] & 0x3F) << 12 | (uint32_t)(p[2] & 0x3F) << 6 | (uint32_t)(p[3] & 0x3F)) - 0x10000u;
            r[n++] = (wchar_t)(0xD800 + (u >> 10 & 0x3FF)); r[n++] = (wchar_t)(0xDC00 + (u & 0x3FF)); p += 4;
        } else { r[n++] = 0xFFFD; p++; }
    }
    r[n] = 0;
    return r;
}
/* into `out`; false: it does not fit */
static int fwNarrow(const wchar_t* w, char* out, size_t n) { return WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL) > 0; }
static char* fwNarrowed(const wchar_t* w) {   /* (malloc'd) */
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char* r = n > 0 ? (char*)malloc((size_t)n) : NULL;
    if (r) WideCharToMultiByte(CP_UTF8, 0, w, -1, r, n, NULL, NULL);
    return r;
}
static DWORD fwAttributes(const char* path) {
    wchar_t* w = fwWide(path);
    DWORD a = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    free(w);
    return a;
}
/* the arguments of the program: those main gets are in the code page */
static void fwArguments(int* argc, char*** argv) {
    typedef LPWSTR* (WINAPI* SplitFn)(LPCWSTR, int*);
    HMODULE shell = LoadLibraryW(L"shell32.dll");
    SplitFn split = shell ? (SplitFn)(void*)GetProcAddress(shell, "CommandLineToArgvW") : NULL;
    int n = 0, i;
    LPWSTR* w = split ? split(GetCommandLineW(), &n) : NULL;
    char** r = w ? (char**)calloc((size_t)n + 1, sizeof(char*)) : NULL;
    if (!r) return;
    for (i = 0; i < n; i++) if (!(r[i] = fwNarrowed(w[i]))) return;
    LocalFree(w);
    *argc = n;
    *argv = r;
}

/* ---- the folders (dirent) ---- */
struct dirent { char d_name[MAX_PATH * 3]; };
typedef struct DIR { HANDLE h; WIN32_FIND_DATAW data; int first; struct dirent entry; } DIR;
static DIR* opendir(const char* path) {
    char pattern[4096];
    wchar_t* w;
    DIR* d;
    size_t n = strlen(path);
    if (n == 0 || n + 3 >= sizeof pattern) return NULL;
    memcpy(pattern, path, n);
    if (pattern[n - 1] != '/' && pattern[n - 1] != '\\') pattern[n++] = '/';
    pattern[n++] = '*';
    pattern[n] = 0;
    d = (DIR*)calloc(1, sizeof *d);
    if (!d) return NULL;
    w = fwWide(pattern);
    d->h = w ? FindFirstFileW(w, &d->data) : INVALID_HANDLE_VALUE;
    free(w);
    if (d->h == INVALID_HANDLE_VALUE) { free(d); return NULL; }
    d->first = 1;
    return d;
}
static struct dirent* readdir(DIR* d) {
    if (!d->first && !FindNextFileW(d->h, &d->data)) return NULL;
    d->first = 0;
    if (!fwNarrow(d->data.cFileName, d->entry.d_name, sizeof d->entry.d_name)) d->entry.d_name[0] = 0;
    return &d->entry;
}
static int closedir(DIR* d) { FindClose(d->h); free(d); return 0; }

/* ---- files ---- */
/* a function of the C runtime with one path */
#define FW_PATH(name, call, bad) static int name(const char* path) { wchar_t* w = fwWide(path); int r = w ? (call) : (bad); free(w); return r; }
FW_PATH(fwMakeDir, _wmkdir(w), -1)
FW_PATH(fwUnlink, _wunlink(w), -1)
FW_PATH(fwRmdir, _wrmdir(w), -1)
static int fwAccess(const char* path, int mode) { wchar_t* w = fwWide(path); int r = w ? _waccess(w, mode) : -1; free(w); return r; }
static int fwChmod(const char* path, int mode) { wchar_t* w = fwWide(path); int r = w ? _wchmod(w, mode) : -1; free(w); return r; }
static int fwUtime(const char* path, struct _utimbuf* t) { wchar_t* w = fwWide(path); int r = w ? _wutime(w, t) : -1; free(w); return r; }
static int fwMkdir(const char* p, int mode) { (void)mode; return fwMakeDir(p); }
static FILE* fwFopen(const char* path, const char* mode) {
    wchar_t* w = fwWide(path);
    wchar_t m[16];
    FILE* f;
    size_t i;
    for (i = 0; mode[i] && i < 15; i++) m[i] = (wchar_t)mode[i];
    m[i] = 0;
    f = w ? _wfopen(w, m) : NULL;
    free(w);
    return f;
}
static int fwOpen3(const char* path, int flags, int mode) { wchar_t* w = fwWide(path); int r = w ? _wopen(w, flags, mode) : -1; free(w); return r; }
static int fwStat(const char* path, struct stat* st) {
    wchar_t* w = fwWide(path);
    struct _stat64 s;
    int r = w ? _wstat64(w, &s) : -1;
    free(w);
    if (r != 0) return -1;
    memset(st, 0, sizeof *st);
    st->st_dev = s.st_dev; st->st_ino = s.st_ino; st->st_mode = s.st_mode; st->st_nlink = s.st_nlink; st->st_uid = s.st_uid; st->st_gid = s.st_gid; st->st_rdev = s.st_rdev;
    st->st_size = s.st_size; st->st_atime = (time_t)s.st_atime; st->st_mtime = (time_t)s.st_mtime; st->st_ctime = (time_t)s.st_ctime;
    return 0;
}
static char* fwGetcwd(char* buf, size_t n) {
    wchar_t w[4096];
    if (!_wgetcwd(w, 4096)) return NULL;
    if (!fwNarrow(w, buf, n)) { errno = ERANGE; return NULL; }
    return buf;
}
#undef access
#undef unlink
#undef rmdir
#undef chmod
#undef chdir
#undef getcwd
#undef mkdir
#undef open
#undef stat
#undef lstat
#define mkdir fwMkdir
#define fopen(path, mode) fwFopen(path, mode)
#define open(path, flags, mode) fwOpen3(path, flags, mode)
#define remove(path) fwUnlink(path)   /* (as _unlink: a folder is not removed) */
#define unlink(path) fwUnlink(path)
#define rmdir(path) fwRmdir(path)
#define access(path, mode) fwAccess(path, mode)
#define chmod(path, mode) fwChmod(path, mode)
#define getcwd(buf, n) fwGetcwd(buf, n)
#define stat(path, st) fwStat(path, st)
#define lstat(path, st) fwStat(path, st)   /* (no symbolic links the builder would see) */
static char* realpath(const char* path, char* resolved) {
    wchar_t* w = fwWide(path);
    wchar_t* full = w ? _wfullpath(NULL, w, 4096) : NULL;
    char* r = full && GetFileAttributesW(full) != INVALID_FILE_ATTRIBUTES ? resolved ? resolved : (char*)malloc(4096) : NULL;
    if (r && !fwNarrow(full, r, 4096)) { if (!resolved) free(r); r = NULL; }
    free(w);
    free(full);
    if (!r) { errno = ENOENT; return NULL; }
    return fwSlashes(r);
}
/* rename onto a file that is there replaces it, as on POSIX */
static int fwRename(const char* from, const char* to) {
    wchar_t* a = fwWide(from);
    wchar_t* b = fwWide(to);
    int r = a && b && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
    free(a);
    free(b);
    return r;
}
#define rename fwRename
static int fwHardLink(const char* there, const char* name) {
    wchar_t* a = fwWide(there);
    wchar_t* b = fwWide(name);
    int r = a && b && CreateHardLinkW(b, a, NULL);
    free(a);
    free(b);
    return r;
}
/* what a compiler wrote: when it is no UTF-8, it is in the code page */
static void fwFromCodePage(FcBuf* b) {
    int n = (int)b->len;
    wchar_t* w;
    char* t;
    if (n == 0 || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, b->p, n, NULL, 0) > 0) return;
    w = (wchar_t*)calloc((size_t)n + 1, sizeof(wchar_t));
    if (w && MultiByteToWideChar(CP_ACP, 0, b->p, n, w, n) > 0 && (t = fwNarrowed(w)) != NULL) { b->len = 0; fcBufStr(b, t); free(t); }
    free(w);
}
/* what `cmd /u` wrote (UTF-16) as UTF-8; anything else as fwFromCodePage */
static void fwFromUtf16(FcBuf* b) {
    size_t n = b->len / 2;
    wchar_t* w;
    char* t;
    if (b->len < 2 || !memchr(b->p, 0, b->len)) { fwFromCodePage(b); return; }
    w = (wchar_t*)calloc(n + 1, sizeof(wchar_t));
    if (!w) return;
    memcpy(w, b->p, n * 2);
    if ((t = fwNarrowed(w)) != NULL) { b->len = 0; fcBufStr(b, t); free(t); }
    free(w);
}
static int utimes(const char* path, const void* times) { (void)times; return fwUtime(path, NULL); }
#define LOCK_SH 1
#define LOCK_EX 2
#define LOCK_NB 4
#define LOCK_UN 8
static int flock(int fd, int op) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    OVERLAPPED o;
    memset(&o, 0, sizeof o);
    if (h == INVALID_HANDLE_VALUE) return -1;
    if (op & LOCK_UN) return UnlockFileEx(h, 0, MAXDWORD, MAXDWORD, &o) ? 0 : -1;
    return LockFileEx(h, ((op & LOCK_EX) ? LOCKFILE_EXCLUSIVE_LOCK : 0) | ((op & LOCK_NB) ? LOCKFILE_FAIL_IMMEDIATELY : 0), 0, MAXDWORD, MAXDWORD, &o) ? 0 : -1;
}
/* the program itself (/proc/self/exe) */
static const char* fwSelfPath(char* buf, size_t n) {
    wchar_t w[4096];
    DWORD k = GetModuleFileNameW(NULL, w, 4096);
    if (k == 0 || k >= 4096 || !fwNarrow(w, buf, n)) return NULL;
    return fwSlashes(buf);
}

/* ---- the machine, the time, the environment ---- */
#define _SC_NPROCESSORS_ONLN 84
static long sysconf(int name) { SYSTEM_INFO si; (void)name; GetSystemInfo(&si); return (long)si.dwNumberOfProcessors; }
/* the time in ticks (100 ns since 0001-01-01, UTC) */
static long long fwNowTicks(void) {
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
    return (long long)u.QuadPart + 504911232000000000LL;
}
#if !defined(__MINGW32__)
struct timeval { long tv_sec; long tv_usec; };
#else
#include <sys/time.h>
#define gettimeofday fwGettimeofday
#endif
static int fwGettimeofday(struct timeval* tv, void* zone) {
    long long t = fwNowTicks() - 621355968000000000LL;   /* (since 1970) */
    (void)zone;
    tv->tv_sec = (long)(t / 10000000LL);
    tv->tv_usec = (long)((t % 10000000LL) / 10);
    return 0;
}
#if !defined(__MINGW32__)
#define gettimeofday fwGettimeofday
#endif
static struct tm* localtime_r(const time_t* t, struct tm* r) { return localtime_s(r, t) == 0 ? r : NULL; }
static struct tm* gmtime_r(const time_t* t, struct tm* r) { return gmtime_s(r, t) == 0 ? r : NULL; }
/* a variable of the environment, for this process and those it starts; NULL or "": away with it (as _putenv_s) */
static int fwSetVariable(const char* name, const char* value) {
    wchar_t* n = fwWide(name);
    wchar_t* v = value && *value ? fwWide(value) : NULL;
    int r = n && SetEnvironmentVariableW(n, v) ? 0 : -1;
    free(n);
    free(v);
    return r;
}
static int setenv(const char* name, const char* value, int overwrite) { (void)overwrite; return fwSetVariable(name, value); }
/* the value as UTF-8; it stays until the end of the program (one that has changed gets a new text) */
typedef struct FwVariable { struct FwVariable* next; char* value; char name[1]; } FwVariable;
static FwVariable* fwVariables;
static SRWLOCK fwVariablesLock = SRWLOCK_INIT;
static char* fwGetenv(const char* name) {
    wchar_t* w = fwWide(name);
    wchar_t* text = NULL;
    char* value = NULL;
    DWORD n = w ? GetEnvironmentVariableW(w, NULL, 0) : 0;
    FwVariable* v;
    if (n > 0 && (text = (wchar_t*)malloc(((size_t)n + 1) * sizeof(wchar_t))) != NULL) {
        text[0] = 0;
        if (GetEnvironmentVariableW(w, text, n + 1) <= n) value = fwNarrowed(text);
    }
    free(w);
    free(text);
    if (!value) return NULL;
    AcquireSRWLockExclusive(&fwVariablesLock);
    for (v = fwVariables; v && strcmp(v->name, name) != 0; v = v->next) { }
    if (!v && (v = (FwVariable*)calloc(1, sizeof *v + strlen(name))) != NULL) { strcpy(v->name, name); v->next = fwVariables; fwVariables = v; }
    if (v && v->value && strcmp(v->value, value) == 0) { free(value); value = v->value; }
    else if (v) v->value = value;
    ReleaseSRWLockExclusive(&fwVariablesLock);
    return value;
}
#define getenv(name) fwGetenv(name)
/* GetEnvironmentStrings as UTF-8: NAME=VALUE, each with its 0, then another 0 (malloc'd) */
static char* fwEnvironment(void) {
    wchar_t* own = GetEnvironmentStringsW();
    size_t n = 0;
    int bytes;
    char* r;
    if (!own) return NULL;
    while (own[n]) n += wcslen(own + n) + 1;
    n++;
    bytes = WideCharToMultiByte(CP_UTF8, 0, own, (int)n, NULL, 0, NULL, NULL);
    r = bytes > 0 ? (char*)malloc((size_t)bytes + 1) : NULL;
    if (r) { WideCharToMultiByte(CP_UTF8, 0, own, (int)n, r, bytes, NULL, NULL); r[bytes] = 0; }
    FreeEnvironmentStringsW(own);
    return r;
}

/* ---- threads (a pthread_t is a handle, a mutex a slim reader/writer lock: PTHREAD_MUTEX_INITIALIZER works) ---- */
typedef HANDLE pthread_t;
typedef SRWLOCK pthread_mutex_t;
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
typedef struct FwThreadStart { void* (*fn)(void*); void* arg; } FwThreadStart;
static unsigned __stdcall fwThreadMain(void* p) { FwThreadStart s = *(FwThreadStart*)p; free(p); s.fn(s.arg); return 0; }
static int pthread_create(pthread_t* t, const void* attr, void* (*fn)(void*), void* arg) {
    FwThreadStart* s = (FwThreadStart*)malloc(sizeof *s);
    (void)attr;
    if (!s) return -1;
    s->fn = fn; s->arg = arg;
    *t = (HANDLE)_beginthreadex(NULL, 0, fwThreadMain, s, 0, NULL);
    if (!*t) { free(s); return -1; }
    return 0;
}
static int pthread_join(pthread_t t, void** result) { (void)result; WaitForSingleObject(t, INFINITE); CloseHandle(t); return 0; }
static int pthread_detach(pthread_t t) { CloseHandle(t); return 0; }
static int pthread_mutex_init(pthread_mutex_t* m, const void* attr) { (void)attr; InitializeSRWLock(m); return 0; }
static int pthread_mutex_lock(pthread_mutex_t* m) { AcquireSRWLockExclusive(m); return 0; }
static int pthread_mutex_unlock(pthread_mutex_t* m) { ReleaseSRWLockExclusive(m); return 0; }
static int pthread_mutex_destroy(pthread_mutex_t* m) { (void)m; return 0; }

/* ---- programs: CreateProcess ---- */
/* one argument of a command line as the C runtime of Windows splits it (CommandLineToArgvW: quotes, backslashes before a quote doubled) */
static void fwQuoteArg(FcBuf* b, const char* a) {
    const char* p;
    if (*a && !strpbrk(a, " \t\n\v\"")) { fcBufStr(b, a); return; }
    fcBufChar(b, '"');
    for (p = a;; p++) {
        int slashes = 0;
        while (*p == '\\') { slashes++; p++; }
        if (!*p) { while (slashes-- > 0) fcBufStr(b, "\\\\"); break; }
        if (*p == '"') { while (slashes-- > 0) fcBufStr(b, "\\\\"); fcBufStr(b, "\\\""); }
        else { while (slashes-- > 0) fcBufChar(b, '\\'); fcBufChar(b, *p); }
    }
    fcBufChar(b, '"');
}
/* CreateProcess with everything in UTF-8; env: NAME=VALUE, each with its 0, then another 0 (NULL: the one of this process) */
static BOOL fwCreateProcess(const char* exe, const char* line, BOOL inherit, DWORD creation, const char* env, const char* workDir, const STARTUPINFOA* si, PROCESS_INFORMATION* pi) {
    STARTUPINFOW w;
    wchar_t* a = fwWide(exe);
    wchar_t* l = fwWide(line);
    wchar_t* d = workDir ? fwWide(workDir) : NULL;
    wchar_t* e = NULL;
    BOOL ok = FALSE;
    memset(&w, 0, sizeof w);
    w.cb = sizeof w;
    w.dwFlags = si->dwFlags; w.wShowWindow = si->wShowWindow;
    w.hStdInput = si->hStdInput; w.hStdOutput = si->hStdOutput; w.hStdError = si->hStdError;
    if (env) {
        size_t n = 0;
        int units;
        while (env[n]) n += strlen(env + n) + 1;
        n++;
        units = MultiByteToWideChar(CP_UTF8, 0, env, (int)n, NULL, 0);
        e = (wchar_t*)calloc((size_t)units + 1, sizeof(wchar_t));
        if (e) MultiByteToWideChar(CP_UTF8, 0, env, (int)n, e, units);
        creation |= CREATE_UNICODE_ENVIRONMENT;
    }
    if (a && l && (!workDir || d) && (!env || e)) ok = CreateProcessW(a, l, NULL, NULL, inherit, creation, e, d, &w, pi);
    free(a); free(l); free(d); free(e);
    return ok;
}
/* the full path of a program: a path as it is (with .exe when that is the file), else the PATH (';') with .exe; NULL: not found (malloc'd) */
static char* fwResolveExe(const char* exe) {
    char buf[MAX_PATH * 2];
    const char* path;
    const char* p;
    DWORD a;
    if (strchr(exe, '/') || strchr(exe, '\\') || (exe[0] && exe[1] == ':')) {
        a = fwAttributes(exe);
        if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) return _strdup(exe);
        snprintf(buf, sizeof buf, "%s.exe", exe);
        a = fwAttributes(buf);
        return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) ? _strdup(buf) : NULL;
    }
    path = getenv("PATH");
    for (p = path ? path : ""; p && *p;) {
        const char* e = strchr(p, ';');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        int k;
        for (k = 0; k < 2 && n > 0 && n + strlen(exe) + 6 < sizeof buf; k++) {
            snprintf(buf, sizeof buf, "%.*s/%s%s", (int)n, p, exe, k == 0 ? ".exe" : "");
            a = fwAttributes(buf);
            if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) return _strdup(fwSlashes(buf));
        }
        p = e ? e + 1 : NULL;
    }
    return NULL;
}
typedef struct FwPipeRead { HANDLE h; FcBuf* into; } FwPipeRead;
static unsigned __stdcall fwPipeReader(void* p) {
    FwPipeRead* r = (FwPipeRead*)p;
    char buf[8192];
    DWORD got;
    while (ReadFile(r->h, buf, sizeof buf, &got, NULL) && got > 0) fcBufPut(r->into, buf, got);
    return 0;
}
/* (the environment of a program is this process's: what a run sets is set around CreateProcess, under this lock) */
static SRWLOCK fwEnvLock = SRWLOCK_INIT;
/* Runs `exe` with the command line `arguments` (it goes behind the quoted program) in workDir (NULL: here); env: NAME=VALUE pairs
 * set for it (NULL-terminated, NULL: none). out/err NULL: the program has this process's streams. The exit code, -1 when it could not be started. */
static int fwRunTimed(const char* exe, const char* arguments, const char* workDir, const char* const* env, FcBuf* out, FcBuf* err, long long* cpuMs);
static int fwRun(const char* exe, const char* arguments, const char* workDir, const char* const* env, FcBuf* out, FcBuf* err) { return fwRunTimed(exe, arguments, workDir, env, out, err, NULL); }
/* (cpuMs: the CPU time of the program, user and kernel - FIRE_BUILD_TIMES; NULL: not wanted) */
static int fwRunTimed(const char* exe, const char* arguments, const char* workDir, const char* const* env, FcBuf* out, FcBuf* err, long long* cpuMs) {
    char* resolved = fwResolveExe(exe);
    FcBuf line = {0};
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    SECURITY_ATTRIBUTES sa;
    HANDLE outRead = NULL, outWrite = NULL, errRead = NULL, errWrite = NULL;
    char* old[8];
    int i, envCount = 0;
    DWORD code = 0, creation = 0;
    BOOL ok;
    if (!resolved) return -1;
    fcBufStr(&line, "");
    fwQuoteArg(&line, resolved);
    if (arguments && *arguments) { fcBufChar(&line, ' '); fcBufStr(&line, arguments); }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&sa, 0, sizeof sa);
    sa.nLength = sizeof sa;
    sa.bInheritHandle = FALSE;
    if (out || err) {
        if (!CreatePipe(&outRead, &outWrite, &sa, 0) || !CreatePipe(&errRead, &errWrite, &sa, 0)) { free(resolved); fcBufFree(&line); return -1; }
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = outWrite;
        si.hStdError = errWrite;
    }
    if (GetConsoleWindow() == NULL) {
        /* forge without a console window of its own (started hidden or detached by an IDE): the compiler, the linker, the VM it runs get none either -
         * otherwise every one of them would open a console window of its own. Their streams stay forge's (named: they are not those of the new console). */
        creation |= CREATE_NO_WINDOW;
        if (!(si.dwFlags & STARTF_USESTDHANDLES)) {
            si.dwFlags |= STARTF_USESTDHANDLES;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
            si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        }
    }
    AcquireSRWLockExclusive(&fwEnvLock);
    for (envCount = 0; env && env[envCount] && envCount < 8; envCount++) {
        const char* eq = strchr(env[envCount], '=');
        char name[256];
        const char* had;
        snprintf(name, sizeof name, "%.*s", eq ? (int)(eq - env[envCount]) : 0, env[envCount]);
        had = getenv(name);
        old[envCount] = had ? _strdup(had) : NULL;
        fwSetVariable(name, eq ? eq + 1 : NULL);
    }
    /* (the writing ends can be inherited only here, under the lock: a compiler another thread starts would keep them open, and the end of this one's output would
     * only come when that other one is done) */
    if (outWrite) SetHandleInformation(outWrite, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    if (errWrite) SetHandleInformation(errWrite, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    ok = fwCreateProcess(resolved, line.p, TRUE, creation, NULL, workDir, &si, &pi);
    if (outWrite) CloseHandle(outWrite);
    if (errWrite) CloseHandle(errWrite);
    for (i = 0; i < envCount; i++) {
        const char* eq = strchr(env[i], '=');
        char name[256];
        snprintf(name, sizeof name, "%.*s", eq ? (int)(eq - env[i]) : 0, env[i]);
        fwSetVariable(name, old[i]);
        free(old[i]);
    }
    ReleaseSRWLockExclusive(&fwEnvLock);
    free(resolved);
    fcBufFree(&line);
    if (!ok) { if (outRead) CloseHandle(outRead); if (errRead) CloseHandle(errRead); return -1; }
    if (out || err) {
        FcBuf ignoredOut = {0}, ignoredErr = {0};
        FwPipeRead re;
        HANDLE t;
        re.h = errRead; re.into = err ? err : &ignoredErr;
        t = (HANDLE)_beginthreadex(NULL, 0, fwPipeReader, &re, 0, NULL);
        {
            FwPipeRead ro;
            ro.h = outRead; ro.into = out ? out : &ignoredOut;
            fwPipeReader(&ro);
        }
        if (t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); }
        CloseHandle(outRead);
        CloseHandle(errRead);
        fcBufFree(&ignoredOut);
        fcBufFree(&ignoredErr);
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    if (cpuMs) {
        FILETIME created, exited, kernel, user;
        if (GetProcessTimes(pi.hProcess, &created, &exited, &kernel, &user)) {
            ULARGE_INTEGER k, u;
            k.LowPart = kernel.dwLowDateTime; k.HighPart = kernel.dwHighDateTime;
            u.LowPart = user.dwLowDateTime; u.HighPart = user.dwHighDateTime;
            *cpuMs = (long long)((k.QuadPart + u.QuadPart) / 10000);
        }
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)code;
}
/* an argv as one command line (argv[0] is the program) */
static const char* fwCommandLineOf(FcCtx* c, char* const* argv) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 1; argv[i]; i++) { if (i > 1) fcBufChar(&b, ' '); fwQuoteArg(&b, argv[i]); }
    return fcBufDone(c, &b);
}

#endif
#endif
