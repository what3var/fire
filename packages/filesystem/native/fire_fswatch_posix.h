/* The file watcher on POSIX systems: inotify on Linux, kqueue and listings on macOS and the BSDs, listings elsewhere. */
#ifndef FIRE_FSWATCH_POSIX_H
#define FIRE_FSWATCH_POSIX_H
#if defined(__linux__) && !defined(FIRE_FSWATCH_SCAN)
#include "fire_fswatch_linux.h"
#else
#include "fire_fswatch_scan.h"
#endif
#endif
