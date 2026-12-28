/* fire native bridge "filesystem": the natives of IO.FileWatcher (the layer of the platform comes before this file: fire_fswatch_posix.h, _win32.h,
 * _none.h; what they share: fire_fswatch_common.h).
 *
 *   __FSWatchSupported()                  true when this system has a native watcher (else IO.FileWatcher compares listings itself)
 *   __FSWatchKind()                       "inotify", "kqueue", "scan", "ReadDirectoryChangesW", "none"
 *   __FSWatchOpen(folder, recursive, ms, skip)
 *                                         a handle (> 0), or -1 (the message: __FSWatchError()); `ms`: how long the folder must be quiet before the
 *                                         listener is told; `skip`: a string[] (or undefined) of names and paths whose subtrees are not watched and
 *                                         tell nothing: a name without a separator ("bin", "node_modules") is such a folder at any depth, an entry with
 *                                         one is a path relative to the folder (an absolute path below the folder is taken as its relative path). The
 *                                         folder itself is still told when it comes or goes, what is in it is not.
 *   __FSWatchRead(handle)                 the raw changes since the last call: [kind, path, old path, kind, ...] (1 created, 2 changed, 3 deleted, 4 renamed;
 *                                         paths relative to the folder, the old path "" except for a rename)
 *   __FSWatchListen(handle, lambda)       the lambda is called on the program's thread once changes came and the folder was quiet for `ms` (with threads;
 *                                         false without: then the program calls __FSWatchRead itself)
 *   __FSWatchClose(handle)
 *
 * The table of watchers is the bridge's; the natives are called one at a time (the lock of the library, the lock of the package in a native build), the
 * queue of a watcher is shared with its thread under its own lock. */
#ifndef FIRE_BRIDGE_FSWATCH_H
#define FIRE_BRIDGE_FSWATCH_H

#include "fire_fswatch_common.h"

static FireFsWatch** g_fireFsw = NULL;
static size_t g_fireFswCount = 0;
static char g_fireFswError[512];

/* UTF-8 as a fire string (UTF-16) */
static Value fire_fsw_str(const char* text, OwnList* list) {
    const unsigned char* t = (const unsigned char*)text;
    size_t n = strlen(text), i = 0, units = 0;
    Str* s;
    /* (count first, then fill) */
    while (i < n) {
        unsigned c = t[i];
        size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        units += len == 4 ? 2 : 1;
        i += len;
    }
    s = allocStr((FireLen)units, list);
    i = 0;
    units = 0;
    while (i < n) {
        unsigned c = t[i];
        uint32_t cp;
        size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        if (i + len > n) len = n - i;
        if (len == 1) cp = c;
        else if (len == 2) cp = ((c & 0x1F) << 6) | (t[i + 1] & 0x3F);
        else if (len == 3) cp = ((c & 0x0F) << 12) | ((t[i + 1] & 0x3F) << 6) | (t[i + 2] & 0x3F);
        else cp = ((c & 0x07) << 18) | ((t[i + 1] & 0x3F) << 12) | ((t[i + 2] & 0x3F) << 6) | (t[i + 3] & 0x3F);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            strChars(s)[units++] = (fire_char16)(0xD800 + (cp >> 10));
            strChars(s)[units++] = (fire_char16)(0xDC00 + (cp & 0x3FF));
        } else {
            strChars(s)[units++] = (fire_char16)cp;
        }
        i += len;
    }
    return StrV(s);
}

static FireFsWatch* fire_fsw_of(Value h) {
    if (h.kind != K_Int || h.i <= 0 || (size_t)h.i > g_fireFswCount) return NULL;
    return g_fireFsw[h.i - 1];
}

#ifdef FIRE_FSW_THREADS
/* (the program's thread, at a safe point: the listeners of the watchers whose changes are due) */
static void fire_fsw_serve(void) {
    size_t i;
    for (i = 0; i < g_fireFswCount; i++) {
        FireFsWatch* w = g_fireFsw[i];
        if (w && w->notify && w->listening) {
            OwnList scratch;
            w->notify = 0;
            ownListInit(&scratch, poolMark(), NULL);
            fire_cbCall(w->listener, 0, NULL, &scratch);
            leave(&scratch);
            fire_cbReport();
        }
    }
}

static void fire_fsw_loop(FireFsWatch* w) {
    while (!w->stop) {
        int wait;
        int tell = 0;
        fire_fsw_lock(&w->lock);
        /* waiting for quiet: wake up when the delay is over */
        wait = w->count > w->told ? (int)w->delayMs : 1000;
        fire_fsw_unlock(&w->lock);
        if (wait < 1) wait = 1;
        fire_fsw_platPump(w, wait);
        if (w->stop) break;
        fire_fsw_lock(&w->lock);
        if (w->listening && w->count > w->told && fire_fsw_nowMs() - w->lastEvent >= w->delayMs) {
            w->told = w->count;
            tell = 1;
        }
        fire_fsw_unlock(&w->lock);
        if (tell) {
            w->notify = 1;
            hostRequest();
        }
    }
}

#if defined(_WIN32)
static DWORD WINAPI fire_fsw_thread(LPVOID arg) { fire_fsw_loop((FireFsWatch*)arg); return 0; }
#else
static void* fire_fsw_thread(void* arg) { fire_fsw_loop((FireFsWatch*)arg); return NULL; }
#endif
#endif

static void fire_fsw_free(FireFsWatch* w) {
#ifdef FIRE_FSW_THREADS
    if (w->started) {
        w->stop = 1;
        fire_fsw_platWake(w);
#if defined(_WIN32)
        WaitForSingleObject(w->thread, INFINITE);
        CloseHandle(w->thread);
#else
        pthread_join(w->thread, NULL);
#endif
    }
#endif
    fire_fsw_platClose(w);
    fire_fsw_clearQueue(w);
    free(w->events);
    fire_fsw_skipFree(w);
    if (w->listening) release(w->listener);
    fire_fsw_lockFree(&w->lock);
    free(w->root);
    free(w);
}

static Value fire_fsw_Supported(void) { return Bool(FIRE_FSW_NATIVE != 0); }

static Value fire_fsw_Kind(OwnList* list) { return fire_fsw_str(FIRE_FSW_KIND, list); }

static Value fire_fsw_Error(OwnList* list) { return fire_fsw_str(g_fireFswError, list); }

static Value fire_fsw_Open(Value folder, Value recursive, Value delay, Value skip) {
    FireFsWatch* w;
    FireLen n;
    char* root;
    size_t i, slot = g_fireFswCount;
    if (folder.kind != K_String) { snprintf(g_fireFswError, sizeof g_fireFswError, "The folder must be a text."); return Int(-1); }
    n = strOf(folder)->length;
    root = (char*)malloc(blockSize(5, n, 3));
    w = (FireFsWatch*)calloc(1, sizeof(FireFsWatch));
    if (!root || !w) { free(root); free(w); snprintf(g_fireFswError, sizeof g_fireFswError, "Out of memory."); return Int(-1); }
    strToUtf8(folder, root, blockSize(5, n, 3));
    /* (without the separator at the end, so that the paths join with one) */
    {
        size_t len = strlen(root);
        while (len > 1 && (root[len - 1] == '/' || root[len - 1] == '\\')) root[--len] = 0;
    }
    w->root = root;
    w->recursive = recursive.kind == K_Bool ? (recursive.i != 0) : (recursive.i != 0);
    w->delayMs = delay.kind == K_Int && delay.i > 0 ? delay.i : 100;
    w->listener = Undef();
    if (skip.kind == K_Array) {
        FireLen k;
        for (k = 0; k < arrOf(skip)->length; k++) {
            Value item = arrItems(arrOf(skip))[k];
            if (item.kind == K_String) {
                FireLen len = strOf(item)->length;
                char* text = (char*)malloc(blockSize(5, len, 3));
                if (text) { strToUtf8(item, text, blockSize(5, len, 3)); fire_fsw_skipAdd(w, text); free(text); }
            }
        }
    }
    fire_fsw_lockInit(&w->lock);
    g_fireFswError[0] = 0;
    if (!fire_fsw_platOpen(w, g_fireFswError, sizeof g_fireFswError)) {
        fire_fsw_free(w);
        return Int(-1);
    }
    for (i = 0; i < g_fireFswCount; i++) if (!g_fireFsw[i]) { slot = i; break; }
    if (slot == g_fireFswCount) {
        FireFsWatch** grown = (FireFsWatch**)realloc(g_fireFsw, (g_fireFswCount + 1) * sizeof(FireFsWatch*));
        if (!grown) { fire_fsw_free(w); snprintf(g_fireFswError, sizeof g_fireFswError, "Out of memory."); return Int(-1); }
        g_fireFsw = grown;
        g_fireFswCount++;
    }
    g_fireFsw[slot] = w;
#ifdef FIRE_FSW_THREADS
    {
        static int registered = 0;
        if (!registered) { registered = 1; hostAddService(fire_fsw_serve); }
#if defined(_WIN32)
        w->thread = CreateThread(NULL, 0, fire_fsw_thread, w, 0, NULL);
        w->started = w->thread != NULL;
#else
        w->started = pthread_create(&w->thread, NULL, fire_fsw_thread, w) == 0;
#endif
    }
#endif
    return Int((int64_t)slot + 1);
}

static Value fire_fsw_Read(Value h, OwnList* list) {
    FireFsWatch* w = fire_fsw_of(h);
    Arr* a;
    size_t i, n;
    if (!w) return Undef();
#ifdef FIRE_FSW_THREADS
    if (!w->started) fire_fsw_platPump(w, 0);
#else
    fire_fsw_platPump(w, 0);
#endif
    fire_fsw_lock(&w->lock);
    n = w->count;
    a = allocArr((FireLen)(n * 3), list);
    for (i = 0; i < n; i++) {
        FireFswEvent* e = &w->events[i];
        arrItems(a)[3 * i] = Int(e->kind);
        arrItems(a)[3 * i + 1] = fire_fsw_str(e->path ? e->path : "", list);
        retain(arrItems(a)[3 * i + 1]);
        arrItems(a)[3 * i + 2] = fire_fsw_str(e->old ? e->old : "", list);
        retain(arrItems(a)[3 * i + 2]);
    }
    fire_fsw_clearQueue(w);
    fire_fsw_unlock(&w->lock);
    return ArrV(a);
}

static Value fire_fsw_Listen(Value h, Value lam) {
    FireFsWatch* w = fire_fsw_of(h);
    if (!w) return Bool(false);
#ifdef FIRE_FSW_THREADS
    if (!w->started) return Bool(false);
    if (w->listening) { release(w->listener); w->listening = 0; w->listener = Undef(); }
    if (lam.kind != K_Lambda) return Bool(true);
    retain(lamKeep(lam));
    w->listener = lam;
    w->listening = 1;
    return Bool(true);
#else
    (void)lam;
    return Bool(false);
#endif
}

static Value fire_fsw_Close(Value h) {
    FireFsWatch* w = fire_fsw_of(h);
    if (!w) return Bool(false);
    g_fireFsw[h.i - 1] = NULL;
    fire_fsw_free(w);
    return Bool(true);
}

/* (the end of a program: its watchers go) */
static void fire_fsw_reset(void) {
    size_t i;
    for (i = 0; i < g_fireFswCount; i++) if (g_fireFsw[i]) { fire_fsw_free(g_fireFsw[i]); g_fireFsw[i] = NULL; }
}

#endif
