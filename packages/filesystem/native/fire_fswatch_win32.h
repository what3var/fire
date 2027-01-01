/* The file watcher on Windows: ReadDirectoryChangesW on the folder (with bWatchSubtree for the subfolders), overlapped, so that the thread waits for the
 * change or for the event that stops it. FILE_ACTION_RENAMED_OLD_NAME and _NEW_NAME follow each other: a rename; the names come as UTF-16 and go to the
 * queue as UTF-8. */
#ifndef FIRE_FSWATCH_WIN32_H
#define FIRE_FSWATCH_WIN32_H

#include <windows.h>
#include "fire_fswatch_common.h"

#define FIRE_FSW_NATIVE 1
#define FIRE_FSW_KIND "ReadDirectoryChangesW"

typedef struct FireFswPlat {
    HANDLE dir;
    HANDLE changed;
    HANDLE wake;
    OVERLAPPED ov;
    DWORD buffer[16384];
    int pending;
    char* renameFrom;
} FireFswPlat;

static char* fire_fsw_fromWide(const WCHAR* s, int chars) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, chars, NULL, 0, NULL, NULL);
    char* r = (char*)malloc((size_t)n + 1);
    if (!r) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, s, chars, r, n, NULL, NULL);
    r[n] = 0;
    return r;
}

static int fire_fsw_arm(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    DWORD filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_ATTRIBUTES;
    memset(&p->ov, 0, sizeof p->ov);
    p->ov.hEvent = p->changed;
    p->pending = ReadDirectoryChangesW(p->dir, p->buffer, (DWORD)sizeof p->buffer, w->recursive ? TRUE : FALSE, filter, NULL, &p->ov, NULL) ? 1 : 0;
    return p->pending;
}

static int fire_fsw_platOpen(FireFsWatch* w, char* error, size_t errorSize) {
    FireFswPlat* p = (FireFswPlat*)calloc(1, sizeof(FireFswPlat));
    WCHAR wide[1024];
    if (!p) { snprintf(error, errorSize, "Out of memory."); return 0; }
    if (MultiByteToWideChar(CP_UTF8, 0, w->root, -1, wide, 1024) == 0) { snprintf(error, errorSize, "The path is too long."); free(p); return 0; }
    p->dir = CreateFileW(wide, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    if (p->dir == INVALID_HANDLE_VALUE) {
        snprintf(error, errorSize, "The folder '%s' does not exist or cannot be watched (error %lu).", w->root, (unsigned long)GetLastError());
        free(p);
        return 0;
    }
    p->changed = CreateEventW(NULL, TRUE, FALSE, NULL);
    p->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    w->plat = p;
    if (!fire_fsw_arm(w)) {
        snprintf(error, errorSize, "The folder '%s' cannot be watched (error %lu).", w->root, (unsigned long)GetLastError());
        return 0;
    }
    return 1;
}

static void fire_fsw_platPump(FireFsWatch* w, int waitMs) {
    FireFswPlat* p = w->plat;
    HANDLE both[2];
    DWORD got = 0, r;
    if (!p->pending && !fire_fsw_arm(w)) return;
    both[0] = p->changed;
    both[1] = p->wake;
    r = WaitForMultipleObjects(2, both, FALSE, waitMs > 0 ? (DWORD)waitMs : 0);
    if (r != WAIT_OBJECT_0) return;
    if (!GetOverlappedResult(p->dir, &p->ov, &got, FALSE)) { p->pending = 0; return; }
    p->pending = 0;
    fire_fsw_lock(&w->lock);
    if (got == 0) {
        /* (the buffer overflowed: something changed) */
        fire_fsw_push(w, FIRE_FSW_CHANGED, "", NULL);
    } else {
        unsigned char* at = (unsigned char*)p->buffer;
        for (;;) {
            FILE_NOTIFY_INFORMATION* e = (FILE_NOTIFY_INFORMATION*)at;
            char* rel = fire_fsw_fromWide(e->FileName, (int)(e->FileNameLength / sizeof(WCHAR)));
            if (rel) {
                if (e->Action == FILE_ACTION_ADDED) fire_fsw_push(w, FIRE_FSW_CREATED, rel, NULL);
                else if (e->Action == FILE_ACTION_REMOVED) fire_fsw_push(w, FIRE_FSW_DELETED, rel, NULL);
                else if (e->Action == FILE_ACTION_MODIFIED) {
                    char* full = fire_fsw_join(w->root, rel);
                    WCHAR wfull[1024];
                    DWORD attributes = INVALID_FILE_ATTRIBUTES;
                    if (full && MultiByteToWideChar(CP_UTF8, 0, full, -1, wfull, 1024) != 0) attributes = GetFileAttributesW(wfull);
                    /* (a folder "changes" when something in it does: that is reported for the thing itself) */
                    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) fire_fsw_push(w, FIRE_FSW_CHANGED, rel, NULL);
                    free(full);
                } else if (e->Action == FILE_ACTION_RENAMED_OLD_NAME) {
                    free(p->renameFrom);
                    p->renameFrom = rel;
                    rel = NULL;
                } else if (e->Action == FILE_ACTION_RENAMED_NEW_NAME) {
                    if (p->renameFrom) { fire_fsw_push(w, FIRE_FSW_RENAMED, rel, p->renameFrom); free(p->renameFrom); p->renameFrom = NULL; }
                    else fire_fsw_push(w, FIRE_FSW_CREATED, rel, NULL);
                }
                free(rel);
            }
            if (e->NextEntryOffset == 0) break;
            at += e->NextEntryOffset;
        }
    }
    if (p->renameFrom) { fire_fsw_push(w, FIRE_FSW_DELETED, p->renameFrom, NULL); free(p->renameFrom); p->renameFrom = NULL; }
    fire_fsw_unlock(&w->lock);
    fire_fsw_arm(w);
}

static void fire_fsw_platWake(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    if (p) SetEvent(p->wake);
}

static void fire_fsw_platClose(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    if (!p) return;
    if (p->pending) {
        DWORD got;
        CancelIo(p->dir);
        GetOverlappedResult(p->dir, &p->ov, &got, TRUE);
    }
    CloseHandle(p->dir);
    CloseHandle(p->changed);
    CloseHandle(p->wake);
    free(p->renameFrom);
    free(p);
    w->plat = NULL;
}

#endif
