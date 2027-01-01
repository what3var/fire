/* The file watcher on Linux: inotify. One watch per folder (the subfolders get theirs when they come, and what was created in a new folder before its watch
 * was there is reported from a listing of it); a move inside the tree is a rename (IN_MOVED_FROM and IN_MOVED_TO with the same cookie), a move out of it a
 * delete, into it a create. The thread waits in poll() on the inotify descriptor and a pipe that wakes it to stop. */
#ifndef FIRE_FSWATCH_LINUX_H
#define FIRE_FSWATCH_LINUX_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "fire_fswatch_common.h"

#define FIRE_FSW_NATIVE 1
#define FIRE_FSW_KIND "inotify"

typedef struct FireFswDir { int wd; char* rel; } FireFswDir;
typedef struct FireFswPlat {
    int fd;
    int wake[2];
    FireFswDir* dirs;
    size_t dirCount, dirCap;
    /* a move whose second half has not come yet */
    uint32_t moveCookie;
    char* moveFrom;
} FireFswPlat;

#define FIRE_FSW_MASK (IN_CREATE | IN_DELETE | IN_MODIFY | IN_CLOSE_WRITE | IN_ATTRIB | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_ONLYDIR)

static const char* fire_fsw_dirOf(FireFswPlat* p, int wd) {
    size_t i;
    for (i = 0; i < p->dirCount; i++) if (p->dirs[i].wd == wd) return p->dirs[i].rel;
    return NULL;
}

static void fire_fsw_forget(FireFswPlat* p, int wd) {
    size_t i;
    for (i = 0; i < p->dirCount; i++) if (p->dirs[i].wd == wd) {
        free(p->dirs[i].rel);
        p->dirs[i] = p->dirs[--p->dirCount];
        return;
    }
}

/* Watches the folder `rel` (and, recursively, its subfolders); `report`: what is in it already counts as created (a folder that just came). */
static void fire_fsw_addTree(FireFsWatch* w, const char* rel, int report) {
    FireFswPlat* p = w->plat;
    char* full = rel[0] ? fire_fsw_join(w->root, rel) : fire_fsw_dup(w->root);
    int wd;
    DIR* d;
    struct dirent* e;
    /* (a skipped folder gets no watch, and nothing in it is listed) */
    if (rel[0] && fire_fsw_skipped(w, rel)) { free(full); return; }
    if (!full) return;
    wd = inotify_add_watch(p->fd, full, FIRE_FSW_MASK);
    if (wd >= 0) {
        size_t i;
        int known = 0;
        for (i = 0; i < p->dirCount; i++) if (p->dirs[i].wd == wd) { free(p->dirs[i].rel); p->dirs[i].rel = fire_fsw_dup(rel); known = 1; }
        if (!known) {
            if (p->dirCount == p->dirCap) {
                size_t cap = p->dirCap ? p->dirCap * 2 : 16;
                FireFswDir* nd = (FireFswDir*)realloc(p->dirs, cap * sizeof(FireFswDir));
                if (nd) { p->dirs = nd; p->dirCap = cap; }
            }
            if (p->dirCount < p->dirCap) {
                p->dirs[p->dirCount].wd = wd;
                p->dirs[p->dirCount].rel = fire_fsw_dup(rel);
                p->dirCount++;
            }
        }
    }
    d = opendir(full);
    if (d) {
        while ((e = readdir(d)) != NULL) {
            struct stat st;
            char* child;
            char* childFull;
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
            child = fire_fsw_join(rel, e->d_name);
            childFull = fire_fsw_join(w->root, child);
            if (child && childFull && lstat(childFull, &st) == 0) {
                if (report) fire_fsw_push(w, FIRE_FSW_CREATED, child, NULL);
                if (S_ISDIR(st.st_mode) && w->recursive) fire_fsw_addTree(w, child, report);
            }
            free(child);
            free(childFull);
        }
        closedir(d);
    }
    free(full);
}

/* The watched folders below `from` now are below `to` (a folder was renamed inside the tree). */
static void fire_fsw_moveTree(FireFswPlat* p, const char* from, const char* to) {
    size_t i, nf = strlen(from);
    for (i = 0; i < p->dirCount; i++) {
        char* rel = p->dirs[i].rel;
        if (strncmp(rel, from, nf) == 0 && (rel[nf] == 0 || rel[nf] == FIRE_FSW_SEP)) {
            char* moved = (char*)malloc(strlen(to) + strlen(rel + nf) + 1);
            if (!moved) continue;
            strcpy(moved, to);
            strcat(moved, rel + nf);
            free(rel);
            p->dirs[i].rel = moved;
        }
    }
}

static void fire_fsw_flushMove(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    if (!p->moveFrom) return;
    fire_fsw_push(w, FIRE_FSW_DELETED, p->moveFrom, NULL);
    free(p->moveFrom);
    p->moveFrom = NULL;
}

static int fire_fsw_platOpen(FireFsWatch* w, char* error, size_t errorSize) {
    FireFswPlat* p = (FireFswPlat*)calloc(1, sizeof(FireFswPlat));
    struct stat st;
    if (!p) { snprintf(error, errorSize, "Out of memory."); return 0; }
    if (stat(w->root, &st) != 0 || !S_ISDIR(st.st_mode)) {
        snprintf(error, errorSize, "The folder '%s' does not exist.", w->root);
        free(p);
        return 0;
    }
    p->fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (p->fd < 0) {
        snprintf(error, errorSize, "inotify could not be started: %s", strerror(errno));
        free(p);
        return 0;
    }
    if (pipe(p->wake) != 0) { p->wake[0] = p->wake[1] = -1; }
    else {
        fcntl(p->wake[0], F_SETFL, O_NONBLOCK);
        fcntl(p->wake[1], F_SETFL, O_NONBLOCK);
    }
    w->plat = p;
    fire_fsw_addTree(w, "", 0);
    if (p->dirCount == 0) {
        snprintf(error, errorSize, "The folder '%s' cannot be watched: %s", w->root, strerror(errno));
        return 0;
    }
    return 1;
}

/* Waits up to `waitMs` (0: not at all) for changes and puts them into the queue (the caller holds the lock only around the queue: here it is taken per batch). */
static void fire_fsw_platPump(FireFsWatch* w, int waitMs) {
    FireFswPlat* p = w->plat;
    char buffer[16384] __attribute__((aligned(__alignof__(struct inotify_event))));
    struct pollfd fds[2];
    ssize_t n;
    fds[0].fd = p->fd;
    fds[0].events = POLLIN;
    fds[1].fd = p->wake[0];
    fds[1].events = POLLIN;
    if (waitMs > 0 && poll(fds, p->wake[0] >= 0 ? 2 : 1, waitMs) <= 0) return;
    if (p->wake[0] >= 0) { char c; while (read(p->wake[0], &c, 1) > 0) { } }
    for (;;) {
        char* at;
        n = read(p->fd, buffer, sizeof buffer);
        if (n <= 0) break;
        fire_fsw_lock(&w->lock);
        for (at = buffer; at < buffer + n; ) {
            struct inotify_event* e = (struct inotify_event*)at;
            const char* dir = fire_fsw_dirOf(p, e->wd);
            at += sizeof(struct inotify_event) + e->len;
            if (e->mask & IN_Q_OVERFLOW) { fire_fsw_push(w, FIRE_FSW_CHANGED, "", NULL); continue; }
            if (e->mask & IN_IGNORED) { fire_fsw_forget(p, e->wd); continue; }
            if (!dir || e->len == 0) continue;
            {
                char* rel = fire_fsw_join(dir, e->name);
                int isDir = (e->mask & IN_ISDIR) != 0;
                if (!rel) continue;
                if (p->moveFrom && !((e->mask & IN_MOVED_TO) && e->cookie == p->moveCookie)) fire_fsw_flushMove(w);
                if (e->mask & IN_MOVED_FROM) {
                    p->moveFrom = rel;
                    p->moveCookie = e->cookie;
                    continue;
                }
                if (e->mask & IN_MOVED_TO) {
                    if (p->moveFrom && e->cookie == p->moveCookie) {
                        fire_fsw_push(w, FIRE_FSW_RENAMED, rel, p->moveFrom);
                        if (isDir) fire_fsw_moveTree(p, p->moveFrom, rel);
                        free(p->moveFrom);
                        p->moveFrom = NULL;
                    } else {
                        fire_fsw_push(w, FIRE_FSW_CREATED, rel, NULL);
                        if (isDir && w->recursive) fire_fsw_addTree(w, rel, 1);
                    }
                } else if (e->mask & IN_CREATE) {
                    fire_fsw_push(w, FIRE_FSW_CREATED, rel, NULL);
                    if (isDir && w->recursive) fire_fsw_addTree(w, rel, 1);
                } else if (e->mask & IN_DELETE) {
                    fire_fsw_push(w, FIRE_FSW_DELETED, rel, NULL);
                } else if (!isDir && (e->mask & (IN_MODIFY | IN_CLOSE_WRITE | IN_ATTRIB))) {
                    fire_fsw_push(w, FIRE_FSW_CHANGED, rel, NULL);
                }
                free(rel);
            }
        }
        /* (a move out of the tree has no second half) */
        fire_fsw_flushMove(w);
        fire_fsw_unlock(&w->lock);
    }
}

static void fire_fsw_platWake(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    if (p && p->wake[1] >= 0) { char c = 1; if (write(p->wake[1], &c, 1) < 0) { } }
}

static void fire_fsw_platClose(FireFsWatch* w) {
    FireFswPlat* p = w->plat;
    size_t i;
    if (!p) return;
    close(p->fd);
    if (p->wake[0] >= 0) { close(p->wake[0]); close(p->wake[1]); }
    for (i = 0; i < p->dirCount; i++) free(p->dirs[i].rel);
    free(p->dirs);
    free(p->moveFrom);
    free(p);
    w->plat = NULL;
}

#endif
