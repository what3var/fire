/* fire native bridge "filesystem", the file watcher (IO.FileWatcher, docs/stdlib/filesystem.md): what the platforms share. A watcher is a folder (with or
 * without its subfolders) and a queue of raw changes - created, changed, deleted, renamed, each a path relative to the folder - that the platform layer
 * fills (fire_fswatch_linux.h: inotify, fire_fswatch_kqueue.h: kqueue on macOS and the BSDs, fire_fswatch_win32.h: ReadDirectoryChangesW,
 * fire_fswatch_none.h: nothing - the fire side then compares listings itself). The fire side takes the queue (`__FSWatchRead`), merges what belongs
 * together and waits until a file is quiet.
 *
 * With threads (a native build with fire threads, the library of the VM) each watcher has a thread that waits for the system and fills the queue; once
 * the folder was quiet for the delay it asks the program (hostRequest) to run the service at its next safe point, which calls the lambda of
 * `__FSWatchListen` on the program's thread (in a UI program: between two cycles of the window). Without threads `__FSWatchRead` asks the system
 * itself, without waiting. */
#ifndef FIRE_FSWATCH_COMMON_H
#define FIRE_FSWATCH_COMMON_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if (defined(FIRE_THREADS) || defined(FIRE_LIBRARY)) && !defined(__EMSCRIPTEN__) && !defined(FIRE_FSWATCH_NO_THREADS) && (defined(_WIN32) || defined(__unix__) || defined(__APPLE__))
#define FIRE_FSW_THREADS 1
#if defined(_WIN32)
#include <windows.h>
typedef CRITICAL_SECTION FireFswLock;
#define fire_fsw_lockInit(l) InitializeCriticalSection(l)
#define fire_fsw_lockFree(l) DeleteCriticalSection(l)
#define fire_fsw_lock(l) EnterCriticalSection(l)
#define fire_fsw_unlock(l) LeaveCriticalSection(l)
#else
#include <pthread.h>
typedef pthread_mutex_t FireFswLock;
#define fire_fsw_lockInit(l) pthread_mutex_init((l), NULL)
#define fire_fsw_lockFree(l) pthread_mutex_destroy(l)
#define fire_fsw_lock(l) pthread_mutex_lock(l)
#define fire_fsw_unlock(l) pthread_mutex_unlock(l)
#endif
#else
typedef int FireFswLock;
#define fire_fsw_lockInit(l) ((void)(l))
#define fire_fsw_lockFree(l) ((void)(l))
#define fire_fsw_lock(l) ((void)(l))
#define fire_fsw_unlock(l) ((void)(l))
#endif

#if defined(_WIN32)
#define FIRE_FSW_SEP '\\'
#else
#define FIRE_FSW_SEP '/'
#endif

enum { FIRE_FSW_CREATED = 1, FIRE_FSW_CHANGED = 2, FIRE_FSW_DELETED = 3, FIRE_FSW_RENAMED = 4 };

typedef struct FireFswEvent { int kind; char* path; char* old; } FireFswEvent;

/* (the platform's own state: FireFswPlat, defined by the layer before it includes this file's second part) */
struct FireFswPlat;

typedef struct FireFsWatch {
    char* root;                 /* the folder, as given (UTF-8, without a separator at the end) */
    int recursive;
    /* the subtrees that are skipped (UTF-8; the folder or file names without a separator match at any depth, entries with one are paths relative to the root) */
    char** skip;
    size_t skipCount;
    int64_t delayMs;
    FireFswLock lock;
    FireFswEvent* events;
    size_t count, cap;
    int64_t lastEvent;          /* when the last raw change came in (ms) */
    size_t told;                /* how many events of the queue the program was told about */
    volatile int notify;        /* the service should call the listener */
    volatile int stop;
    int listening;
    Value listener;
    struct FireFswPlat* plat;
#ifdef FIRE_FSW_THREADS
#if defined(_WIN32)
    HANDLE thread;
#else
    pthread_t thread;
#endif
    int started;
#endif
} FireFsWatch;

static int64_t fire_fsw_nowMs(void) {
#if defined(_WIN32)
    return (int64_t)GetTickCount64();
#elif defined(__unix__) || defined(__APPLE__)
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#else
    return 0;
#endif
}

static char* fire_fsw_dup(const char* s) {
    size_t n = strlen(s);
    char* r = (char*)malloc(n + 1);
    if (r) memcpy(r, s, n + 1);
    return r;
}

/* "a" + "b" -> "a/b" ("" + "b" -> "b") */
static char* fire_fsw_join(const char* a, const char* b) {
    size_t na = strlen(a), nb = strlen(b);
    char* r = (char*)malloc(na + nb + 2);
    if (!r) return NULL;
    if (na == 0) { memcpy(r, b, nb + 1); return r; }
    memcpy(r, a, na);
    r[na] = FIRE_FSW_SEP;
    memcpy(r + na + 1, b, nb + 1);
    return r;
}

/* Two names the same (on Windows ignoring case). */
static int fire_fsw_nameEq(const char* a, size_t na, const char* b, size_t nb) {
    size_t i;
    if (na != nb) return 0;
    for (i = 0; i < na; i++) {
        char x = a[i], y = b[i];
#if defined(_WIN32)
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
#endif
        if (x != y) return 0;
    }
    return 1;
}

/* One entry of the skip list as given -> as it is kept: the separator of the system, none at the start or the end, a path below the root relative to it. */
static char* fire_fsw_skipEntry(const FireFsWatch* w, const char* entry) {
    char* r = fire_fsw_dup(entry);
    size_t n, rootLen;
    char* start;
    if (!r) return NULL;
    for (n = 0; r[n]; n++) if (r[n] == '/' || r[n] == '\\') { if (FIRE_FSW_SEP == '\\' || r[n] == '/') r[n] = FIRE_FSW_SEP; }
    rootLen = w->root ? strlen(w->root) : 0;
    start = r;
    if (rootLen && strlen(r) > rootLen && fire_fsw_nameEq(r, rootLen, w->root, rootLen) && r[rootLen] == FIRE_FSW_SEP) start = r + rootLen + 1;
    while (*start == FIRE_FSW_SEP) start++;
    if (start != r) memmove(r, start, strlen(start) + 1);
    n = strlen(r);
    while (n > 0 && r[n - 1] == FIRE_FSW_SEP) r[--n] = 0;
    if (n == 0) { free(r); return NULL; }
    return r;
}

static void fire_fsw_skipAdd(FireFsWatch* w, const char* entry) {
    char* e = fire_fsw_skipEntry(w, entry);
    char** grown;
    if (!e) return;
    grown = (char**)realloc(w->skip, (w->skipCount + 1) * sizeof(char*));
    if (!grown) { free(e); return; }
    w->skip = grown;
    w->skip[w->skipCount++] = e;
}

static void fire_fsw_skipFree(FireFsWatch* w) {
    size_t i;
    for (i = 0; i < w->skipCount; i++) free(w->skip[i]);
    free(w->skip);
    w->skip = NULL;
    w->skipCount = 0;
}

/* Whether the folder or file `rel` (relative to the root, separators of the system) is on the skip list: its own name, or its path. */
static int fire_fsw_skipped(const FireFsWatch* w, const char* rel) {
    size_t i, n = strlen(rel);
    const char* name = rel;
    const char* at;
    if (w->skipCount == 0 || n == 0) return 0;
    for (at = rel; *at; at++) if (*at == FIRE_FSW_SEP) name = at + 1;
    for (i = 0; i < w->skipCount; i++) {
        const char* e = w->skip[i];
        size_t ne = strlen(e);
        if (strchr(e, FIRE_FSW_SEP)) { if (fire_fsw_nameEq(e, ne, rel, n)) return 1; }
        else if (fire_fsw_nameEq(e, ne, name, strlen(name))) return 1;
    }
    return 0;
}

/* Whether something is below a skipped folder (the folder itself is not: that it came or went is still told). */
static int fire_fsw_underSkipped(const FireFsWatch* w, const char* rel) {
    size_t n;
    char* part;
    int found = 0;
    if (w->skipCount == 0) return 0;
    part = fire_fsw_dup(rel);
    if (!part) return 0;
    for (n = 0; part[n]; n++) {
        if (part[n] == FIRE_FSW_SEP) {
            part[n] = 0;
            if (fire_fsw_skipped(w, part)) found = 1;
            part[n] = FIRE_FSW_SEP;
            if (found) break;
        }
    }
    free(part);
    return found;
}

/* A raw change into the queue (the layer calls it with the lock held - or without threads). Paths relative to the root. */
static void fire_fsw_push(FireFsWatch* w, int kind, const char* path, const char* old) {
    if (w->skipCount) {
        int inside = fire_fsw_underSkipped(w, path);
        int oldInside = old ? fire_fsw_underSkipped(w, old) : inside;
        if (inside && oldInside) return;
        /* (moved out of or into a skipped folder: only the half that is seen counts) */
        if (inside) { path = old; kind = FIRE_FSW_DELETED; old = NULL; }
        else if (oldInside) { kind = FIRE_FSW_CREATED; old = NULL; }
    }
    if (w->count == w->cap) {
        size_t cap = w->cap ? w->cap * 2 : 32;
        FireFswEvent* e = (FireFswEvent*)realloc(w->events, cap * sizeof(FireFswEvent));
        if (!e) return;
        w->events = e;
        w->cap = cap;
    }
    w->events[w->count].kind = kind;
    w->events[w->count].path = fire_fsw_dup(path);
    w->events[w->count].old = old ? fire_fsw_dup(old) : NULL;
    w->count++;
    w->lastEvent = fire_fsw_nowMs();
}

static void fire_fsw_clearQueue(FireFsWatch* w) {
    size_t i;
    for (i = 0; i < w->count; i++) { free(w->events[i].path); free(w->events[i].old); }
    w->count = 0;
    w->told = 0;
}

#endif
