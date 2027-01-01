/* The file watcher where the system has nothing for it (boards, the browser, DOS): no native watcher - IO.FileWatcher compares listings of the folder
 * itself (its polling, the same as when the natives are missing). */
#ifndef FIRE_FSWATCH_NONE_H
#define FIRE_FSWATCH_NONE_H

#include "fire_fswatch_common.h"

#define FIRE_FSW_NATIVE 0
#define FIRE_FSW_KIND "none"

typedef struct FireFswPlat { int unused; } FireFswPlat;

static int fire_fsw_platOpen(FireFsWatch* w, char* error, size_t errorSize) {
    (void)w;
    snprintf(error, errorSize, "This system cannot watch folders.");
    return 0;
}
static void fire_fsw_platPump(FireFsWatch* w, int waitMs) { (void)w; (void)waitMs; }
static void fire_fsw_platWake(FireFsWatch* w) { (void)w; }
static void fire_fsw_platClose(FireFsWatch* w) { (void)w; }

#endif
