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

/* A raw change into the queue (the layer calls it with the lock held - or without threads). Paths relative to the root. */
static void fire_fsw_push(FireFsWatch* w, int kind, const char* path, const char* old) {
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
