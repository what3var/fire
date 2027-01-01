/* fire native platform layer for POSIX systems (Linux, macOS, the BSDs; also the browser, see platform/wasm): the clock, sleep and - with FIRE_THREADS -
 * pthreads. In C (it compiles as C++ as well). The generated file defines _POSIX_C_SOURCE before it includes anything. */
#ifndef FIRE_PLATFORM_POSIX_H
#define FIRE_PLATFORM_POSIX_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "fire_platform_c.h"
/* FIRE_GREEN_THREADS: the scheduler of fire itself instead of pthreads (std/fire_sched.h; the targets without threads use it - here it is tried on a PC) */
#if defined(FIRE_GREEN_THREADS) && !defined(FIRE_THREADS)
#undef FIRE_GREEN_THREADS
#endif
#if (defined(FIRE_THREADS) || defined(FIRE_LIBRARY)) && !defined(FIRE_GREEN_THREADS)   /* (a library for the VM: a package with a thread of its own) */
#include <pthread.h>
#endif
#if defined(FIRE_THREADS) && !defined(FIRE_GREEN_THREADS)
#define FIRE_PLAT_PARALLEL 1   /* the threads run on all cores at once (fire_rt.h: then without the GIL) */
#endif

#if defined(FIRE_THREADS) && defined(__TINYC__) && !defined(FIRE_TLS_STRUCT) && !defined(FIRE_GREEN_THREADS)
/* TinyCC has no thread-local storage. A build without the GIL (fire_rt.h: FIRE_NO_GIL, then tasks) keeps the few pointers that must be per thread - the
 * running task, the worker, the coroutine of the worker, the windows' tokens - in slots on a key of pthreads (FIRE_TLS_EMULATED, FIRE_TLS_SLOT); a build
 * with the GIL (a debug build, FIRE_GIL) hangs the whole state of a thread on the key (FIRE_TLS_STRUCT, fire_tl()). The key is once per program
 * (FIRE_ONCE: a program of modules in files of their own has FIRE_SPLIT). */
FIRE_ONCE pthread_key_t fire_tlsKey;
FIRE_ONCE pthread_once_t fire_tlsOnce FIRE_ONCE_INIT(PTHREAD_ONCE_INIT);
static void fire_tlsMakeKey(void) { pthread_key_create(&fire_tlsKey, NULL); }
static inline void* fire_tls_get(void) { pthread_once(&fire_tlsOnce, fire_tlsMakeKey); return pthread_getspecific(fire_tlsKey); }
static inline void fire_tls_set(void* p) { pthread_once(&fire_tlsOnce, fire_tlsMakeKey); pthread_setspecific(fire_tlsKey, p); }
typedef struct FireTlsSlots { void* v[8]; } FireTlsSlots;
FIRE_ONCE pthread_key_t fire_tlsSlotKey;
FIRE_ONCE pthread_once_t fire_tlsSlotOnce FIRE_ONCE_INIT(PTHREAD_ONCE_INIT);
static void fire_tlsMakeSlotKey(void) { pthread_key_create(&fire_tlsSlotKey, free); }
static inline FireTlsSlots* fire_tlsSlots(void) {
    FireTlsSlots* s;
    pthread_once(&fire_tlsSlotOnce, fire_tlsMakeSlotKey);
    s = (FireTlsSlots*)pthread_getspecific(fire_tlsSlotKey);
    if (!s) { s = (FireTlsSlots*)calloc(1, sizeof *s); pthread_setspecific(fire_tlsSlotKey, s); }
    return s;
}
#define FIRE_TLS_SLOT(i) (fire_tlsSlots()->v[i])
#if !defined(FIRE_GIL) && !defined(FIRE_DLL) && (defined(__x86_64__) || defined(__i386__))
#define FIRE_TLS_EMULATED 1
#else
#define FIRE_TLS_STRUCT 1
#endif
#endif

static inline int64_t fire_plat_nowMs(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* the same clock in microseconds */
#define FIRE_PLAT_FINE_CLOCK 1
static inline int64_t fire_plat_nowMicros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static inline int64_t fire_plat_unixMicros(void) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

#if !defined(FIRE_PLAT_SLEEP_CUSTOM) && !defined(FIRE_GREEN_THREADS)   /* (a platform with its own sleep, e.g. the browser, defines it after this header) */
static inline void fire_plat_sleepMs(int64_t ms) {
    struct timespec t;
    if (ms < 0) ms = 0;
    t.tv_sec = (time_t)(ms / 1000);
    t.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&t, &t) != 0) {}
}
/* (the end of a sleep: less than a millisecond) */
#define FIRE_PLAT_FINE_SLEEP 1
static inline void fire_plat_sleepMicros(int64_t us) {
    struct timespec t;
    t.tv_sec = 0;
    t.tv_nsec = us > 0 && us < 1000000 ? (long)us * 1000L : 0;
    while (nanosleep(&t, &t) != 0) {}
}
#endif

/* Ends the program. With threads the other threads must not run static destructors under their feet: no cleanup. */
FIRE_NORETURN static inline void fire_plat_exit(int code) {
#ifdef FIRE_THREADS
    _Exit(code);
#else
    exit(code);
#endif
}

#ifdef FIRE_GREEN_THREADS
/* the waiting of the scheduler when nobody can run: the real sleep (a platform may wait its own way: the browser, FIRE_SCHED_IDLE before this header) */
#ifndef FIRE_SCHED_IDLE
static inline void fire_posix_idleMs(int64_t ms) {
    struct timespec t;
    t.tv_sec = (time_t)(ms / 1000);
    t.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&t, &t) != 0) {}
}
#define FIRE_SCHED_IDLE(ms) fire_posix_idleMs(ms)
#endif
/* the switch of the context: ucontext, or the platform's (the browser: the fibers of Emscripten) */
#ifdef FIRE_SCHED_CTX_HEADER
#include FIRE_SCHED_CTX_HEADER
#else
#include "sched/fire_ctx_ucontext.h"
#endif
#include "fire_sched.h"
static inline void fire_plat_sleepMs(int64_t ms) { fire_sched_sleepMs(ms); }
#elif defined(FIRE_THREADS) || defined(FIRE_LIBRARY)
typedef struct { pthread_mutex_t m; } fire_mutex;
typedef struct { pthread_cond_t c; } fire_cond;
typedef struct fire_thread { pthread_t t; } fire_thread;
typedef void (*fire_thread_fn)(void*);

static inline void fire_mutex_init(fire_mutex* m) { pthread_mutex_init(&m->m, NULL); }
static inline void fire_mutex_lock(fire_mutex* m) { pthread_mutex_lock(&m->m); }
static inline void fire_mutex_unlock(fire_mutex* m) { pthread_mutex_unlock(&m->m); }
static inline void fire_cond_init(fire_cond* c) { pthread_cond_init(&c->c, NULL); }
static inline void fire_cond_wait(fire_cond* c, fire_mutex* m) { pthread_cond_wait(&c->c, &m->m); }
/* 1: signalled, 0: timed out. (The real-time clock: macOS has no monotonic clock for condition variables; the runtime only waits in short slices.) */
static inline int fire_cond_waitFor(fire_cond* c, fire_mutex* m, int64_t ms) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    if (ms < 0) ms = 0;
    t.tv_sec += (time_t)(ms / 1000);
    t.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
    return pthread_cond_timedwait(&c->c, &m->m, &t) == 0;
}
static inline void fire_cond_notifyAll(fire_cond* c) { pthread_cond_broadcast(&c->c); }

typedef struct { fire_thread_fn fn; void* arg; } fire_thread_start_box;
static inline void* fire_thread_trampoline(void* p) {
    fire_thread_start_box box = *(fire_thread_start_box*)p;
    free(p);
    box.fn(box.arg);
    return NULL;
}
static inline fire_thread* fire_thread_start(fire_thread_fn fn, void* arg, uint32_t stackBytes) {
    fire_thread* t = (fire_thread*)malloc(sizeof(fire_thread));
    fire_thread_start_box* box = (fire_thread_start_box*)malloc(sizeof(fire_thread_start_box));
    pthread_attr_t attr;
    if (!t || !box) { fputs("fire runtime error: Out of memory.\n", stderr); fire_plat_exit(1); }
    box->fn = fn;
    box->arg = arg;
    pthread_attr_init(&attr);
    if (stackBytes) pthread_attr_setstacksize(&attr, stackBytes < 65536 ? 65536 : stackBytes);
    /* (glibc takes the static thread-local storage from the stack: a small stack fails with EINVAL once the TLS is larger - a split program has a cache per
     * unit for every static inline function with one - so then the default size) */
    if (pthread_create(&t->t, &attr, fire_thread_trampoline, box) != 0
        && (!stackBytes || pthread_create(&t->t, NULL, fire_thread_trampoline, box) != 0)) { fputs("fire runtime error: could not start a thread.\n", stderr); fire_plat_exit(1); }
    pthread_attr_destroy(&attr);
    return t;
}
static inline void fire_thread_join(fire_thread* t) { pthread_join(t->t, NULL); free(t); }
static inline void fire_thread_detach(fire_thread* t) { pthread_detach(t->t); free(t); }
/* the cores of the machine (the workers of the scheduler of tasks) */
#include <unistd.h>
static inline int fire_plat_cores(void) { long n = sysconf(_SC_NPROCESSORS_ONLN); return n > 0 ? (int)n : 1; }
#if !defined(FIRE_GREEN_THREADS) && (!defined(__TINYC__) || defined(FIRE_TLS_EMULATED) || defined(FIRE_VM))   /* (TinyCC: only with the slots above - or in the VM, where one thread uses them) */
#include "fire_coro.h"   /* the coroutines of the tasks (fire_rt.h: FIRE_TASKS) */
#define FIRE_PLAT_CORO 1
#endif
#endif

#include "fire_env_posix.h"   /* (the process: arguments, path, environment variables) */

#endif
