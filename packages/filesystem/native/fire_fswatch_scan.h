/* The file watcher where the system tells less than inotify: macOS and the BSDs (kqueue says that something in a folder changed; then the tree is listed
 * again and compared with the listing before) and any other POSIX system (the comparison every 500 ms). A file is the same when its path is; a path that
 * went and one that came with the same inode are a rename; a file whose size or time of change differs has changed. */
#ifndef FIRE_FSWATCH_SCAN_H
#define FIRE_FSWATCH_SCAN_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#include <sys/event.h>
#define FIRE_FSW_KQUEUE 1
#define FIRE_FSW_KIND "kqueue"
#else
#define FIRE_FSW_KIND "scan"
#endif
#include "fire_fswatch_common.h"

#define FIRE_FSW_NATIVE 1

typedef struct FireFswEntry { char* rel; int isDir; int64_t size; int64_t mtime; uint64_t ino; } FireFswEntry;
typedef struct FireFswList { FireFswEntry* items; size_t count, cap; } FireFswList;
typedef struct FireFswPlat {
    FireFswList known;
    int wake[2];
#ifdef FIRE_FSW_KQUEUE
    int kq;
    int* fds;
    size_t fdCount, fdCap;
#endif
} FireFswPlat;

static void fire_fsw_listAdd(FireFswList* l, const char* rel, const struct stat* st) {
    if (l->count == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 64;
        FireFswEntry* n = (FireFswEntry*)realloc(l->items, cap * sizeof(FireFswEntry));
        if (!n) return;
        l->items = n;
        l->cap = cap;
    }
    l->items[l->count].rel = fire_fsw_dup(rel);
    l->items[l->count].isDir = S_ISDIR(st->st_mode) ? 1 : 0;
    l->items[l->count].size = (int64_t)st->st_size;
#if defined(__APPLE__)
    l->items[l->count].mtime = (int64_t)st->st_mtimespec.tv_sec * 1000000000LL + st->st_mtimespec.tv_nsec;
#else
    l->items[l->count].mtime = (int64_t)st->st_mtim.tv_sec * 1000000000LL + st->st_mtim.tv_nsec;
#endif
    l->items[l->count].ino = (uint64_t)st->st_ino;
    l->count++;
}

static void fire_fsw_listFree(FireFswList* l) {
    size_t i;
    for (i = 0; i < l->count; i++) free(l->items[i].rel);
    free(l->items);
    l->items = NULL;
    l->count = l->cap = 0;
}

static int fire_fsw_entryCmp(const void* a, const void* b) { return strcmp(((const FireFswEntry*)a)->rel, ((const FireFswEntry*)b)->rel); }

static void fire_fsw_scanDir(FireFsWatch* w, const char* rel, FireFswList* out) {
    char* full = rel[0] ? fire_fsw_join(w->root, rel) : fire_fsw_dup(w->root);
    DIR* d;
    struct dirent* e;
    if (!full) return;
    /* (a skipped folder is listed as itself, nothing in it) */
    if (rel[0] && fire_fsw_skipped(w, rel)) { free(full); return; }
    d = opendir(full);
    free(full);
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        struct stat st;
        char* child;
        char* childFull;
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        child = fire_fsw_join(rel, e->d_name);
        childFull = child ? fire_fsw_join(w->root, child) : NULL;
        if (childFull && lstat(childFull, &st) == 0) {
            fire_fsw_listAdd(out, child, &st);
            if (S_ISDIR(st.st_mode) && w->recursive) fire_fsw_scanDir(w, child, out);
        }
        free(child);
        free(childFull);
    }
    closedir(d);
}

static FireFswEntry* fire_fsw_find(FireFswList* l, const char* rel) {
    FireFswEntry key;
    key.rel = (char*)rel;
    return l->count ? (FireFswEntry*)bsearch(&key, l->items, l->count, sizeof(FireFswEntry), fire_fsw_entryCmp) : NULL;
}

/* Lists the tree again and puts the differences to the listing before into the queue. */
static void fire_fsw_rescan(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    FireFswList now = {NULL, 0, 0};
    size_t i, j;
    char* used;
    fire_fsw_scanDir(w, "", &now);
    if (now.count) qsort(now.items, now.count, sizeof(FireFswEntry), fire_fsw_entryCmp);
    used = (char*)calloc(p->known.count + 1, 1);
    fire_fsw_lock(&w->lock);
    for (i = 0; i < now.count; i++) {
        FireFswEntry* n = &now.items[i];
        FireFswEntry* o = fire_fsw_find(&p->known, n->rel);
        if (o) {
            if (used) used[o - p->known.items] = 1;
            if (!n->isDir && (o->size != n->size || o->mtime != n->mtime)) fire_fsw_push(w, FIRE_FSW_CHANGED, n->rel, NULL);
            continue;
        }
        /* new: a rename when a path that went had the same inode */
        {
            const char* renamedFrom = NULL;
            for (j = 0; j < p->known.count; j++) {
                FireFswEntry* g = &p->known.items[j];
                if (used && used[j]) continue;
                if (g->ino == n->ino && g->isDir == n->isDir && !fire_fsw_find(&now, g->rel)) { renamedFrom = g->rel; if (used) used[j] = 1; break; }
            }
            if (renamedFrom) fire_fsw_push(w, FIRE_FSW_RENAMED, n->rel, renamedFrom);
            else fire_fsw_push(w, FIRE_FSW_CREATED, n->rel, NULL);
        }
    }
    for (j = 0; j < p->known.count; j++) {
        if (used && used[j]) continue;
        if (!fire_fsw_find(&now, p->known.items[j].rel)) fire_fsw_push(w, FIRE_FSW_DELETED, p->known.items[j].rel, NULL);
    }
    fire_fsw_unlock(&w->lock);
    free(used);
    fire_fsw_listFree(&p->known);
    p->known = now;
}

#ifdef FIRE_FSW_KQUEUE
/* A kqueue event for every folder of the tree (the descriptors are opened anew after each listing). */
static void fire_fsw_kqWatch(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    size_t i;
    for (i = 0; i < p->fdCount; i++) close(p->fds[i]);
    p->fdCount = 0;
    for (i = 0; i <= p->known.count; i++) {
        const char* rel = i == 0 ? "" : p->known.items[i - 1].rel;
        char* full;
        int fd;
        struct kevent ev;
        if (i > 0 && !p->known.items[i - 1].isDir) continue;
        if (rel[0] && fire_fsw_skipped(w, rel)) continue;
        full = rel[0] ? fire_fsw_join(w->root, rel) : fire_fsw_dup(w->root);
        if (!full) continue;
#ifdef O_EVTONLY
        fd = open(full, O_EVTONLY);
#else
        fd = open(full, O_RDONLY);
#endif
        free(full);
        if (fd < 0) continue;
        if (p->fdCount == p->fdCap) {
            size_t cap = p->fdCap ? p->fdCap * 2 : 32;
            int* n = (int*)realloc(p->fds, cap * sizeof(int));
            if (!n) { close(fd); continue; }
            p->fds = n;
            p->fdCap = cap;
        }
        p->fds[p->fdCount++] = fd;
        EV_SET(&ev, fd, EVFILT_VNODE, EV_ADD | EV_CLEAR, NOTE_WRITE | NOTE_DELETE | NOTE_RENAME | NOTE_EXTEND | NOTE_ATTRIB, 0, NULL);
        kevent(p->kq, &ev, 1, NULL, 0, NULL);
    }
}
#endif

static int fire_fsw_platOpen(FireFsWatch* w, char* error, size_t errorSize) {
    FireFswPlat* p = (FireFswPlat*)calloc(1, sizeof(FireFswPlat));
    struct stat st;
    if (!p) { snprintf(error, errorSize, "Out of memory."); return 0; }
    if (stat(w->root, &st) != 0 || !S_ISDIR(st.st_mode)) {
        snprintf(error, errorSize, "The folder '%s' does not exist.", w->root);
        free(p);
        return 0;
    }
    if (pipe(p->wake) != 0) p->wake[0] = p->wake[1] = -1;
    else { fcntl(p->wake[0], F_SETFL, O_NONBLOCK); fcntl(p->wake[1], F_SETFL, O_NONBLOCK); }
    w->plat = p;
    fire_fsw_scanDir(w, "", &p->known);
    if (p->known.count) qsort(p->known.items, p->known.count, sizeof(FireFswEntry), fire_fsw_entryCmp);
#ifdef FIRE_FSW_KQUEUE
    p->kq = kqueue();
    if (p->kq >= 0) {
        struct kevent ev;
        if (p->wake[0] >= 0) { EV_SET(&ev, p->wake[0], EVFILT_READ, EV_ADD, 0, 0, NULL); kevent(p->kq, &ev, 1, NULL, 0, NULL); }
        fire_fsw_kqWatch(w);
    }
#endif
    return 1;
}

static void fire_fsw_platPump(FireFsWatch* w, int waitMs) {
    FireFswPlat* p = w->plat;
#ifdef FIRE_FSW_KQUEUE
    if (p->kq >= 0 && waitMs > 0) {
        /* (a change of a file's content is not seen in its folder: the tree is compared at least once a second anyway) */
        struct kevent got[16];
        struct timespec ts;
        int n;
        int64_t ms = waitMs < 1000 ? waitMs : 1000;
        ts.tv_sec = (time_t)(ms / 1000);
        ts.tv_nsec = (long)(ms % 1000) * 1000000L;
        n = kevent(p->kq, NULL, 0, got, 16, &ts);
        if (p->wake[0] >= 0) { char c; while (read(p->wake[0], &c, 1) > 0) { } }
        (void)n;
        fire_fsw_rescan(w);
        fire_fsw_kqWatch(w);
        return;
    }
#endif
    if (waitMs > 0) {
        struct pollfd fd;
        fd.fd = p->wake[0];
        fd.events = POLLIN;
        poll(&fd, p->wake[0] >= 0 ? 1 : 0, waitMs < 500 ? waitMs : 500);
        if (p->wake[0] >= 0) { char c; while (read(p->wake[0], &c, 1) > 0) { } }
    }
    fire_fsw_rescan(w);
}

static void fire_fsw_platWake(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    if (p && p->wake[1] >= 0) { char c = 1; if (write(p->wake[1], &c, 1) < 0) { } }
}

static void fire_fsw_platClose(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    if (!p) return;
#ifdef FIRE_FSW_KQUEUE
    {
        size_t i;
        for (i = 0; i < p->fdCount; i++) close(p->fds[i]);
        free(p->fds);
        if (p->kq >= 0) close(p->kq);
    }
#endif
    if (p->wake[0] >= 0) { close(p->wake[0]); close(p->wake[1]); }
    fire_fsw_listFree(&p->known);
    free(p);
    w->plat = NULL;
}

#endif
