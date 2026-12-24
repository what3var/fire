/* fire gpio package: the software PWM on Linux: one thread makes the edges of all PWM lines (the order and the times: fire_gpio_pwm.h). It sleeps until the next
 * edge is due - for ever while no line has a duty between 0 and 100 % -, it exists while there is a PWM line, and it runs with real-time priority where the user
 * may have it (root, or an `rtprio` limit), else like any other thread.
 *
 * Who touches what: the list and the lines in it belong to the mutex. The program changes them with it held and then wakes the thread through an eventfd; a line
 * that was taken out (fire_gpio_pwmStop) is not touched by the thread any more once the call returned, so its descriptor may be closed. The eventfd keeps a wake
 * that comes before the thread sleeps - and it can be written from a signal handler, which a condition variable cannot.
 *
 * The end: the lines go low when the program ends - at its normal end and after an exception (the pins are given back, else atexit), and at SIGINT, SIGTERM,
 * SIGHUP and SIGQUIT where nobody else handles them: the handler only tells the thread, which sets the lines low and then lets the signal end the process as it
 * would have. SIGKILL, a crash and a program with fire threads that ends with an error of the runtime leave the lines as they are.
 *
 * (A test includes this file with FIRE_GPIO_PWM_LINUX_SET defined: lines of its own instead of the ioctl.) */
#ifndef FIRE_GPIO_PWM_LINUX_H
#define FIRE_GPIO_PWM_LINUX_H

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/prctl.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#define FIRE_GPIO_PWM_LEVEL(p) FIRE_GPIO_PWM_LINUX_SET((FireGpioLine*)(p)->line, (p)->level)
#include "fire_gpio_pwm.h"

#define FIRE_GPIO_PWM_MAX 1000            /* Hz */
#define FIRE_GPIO_PWM_TICKS 1000000000.0  /* a tick is a nanosecond */
#define FIRE_GPIO_PWM_SPIN 30000          /* an edge that is this near is waited for, not slept for: waking up takes longer */

/* A PWM line: the scheduler's part first; `all` is the list of the PWM lines, whether they have edges or not. */
typedef struct FireGpioPwmLine { FireGpioPwm pwm; struct FireGpioPwmLine* all; } FireGpioPwmLine;

static struct {
    pthread_mutex_t gate, lock;   /* whoever wants `lock` takes it behind `gate`: the thread, which takes it again and again, lets the others in between */
    FireGpioPwmList list;
    FireGpioPwmLine* all;
    pthread_t thread;
    int running, quit, ended;     /* ended: the process is ending, no line goes high any more */
    int wake;                     /* the eventfd, made once; what is written: 1, or the number of a signal << 32 */
    int atExit;
    struct sigaction before[4];
    int handled[4];
} g_fireGpioPwm = { .gate = PTHREAD_MUTEX_INITIALIZER, .lock = PTHREAD_MUTEX_INITIALIZER };
static const int g_fireGpioPwmSignals[4] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT };

static int64_t fire_gpio_pwmClock(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static void fire_gpio_pwmLock(void) {
    pthread_mutex_lock(&g_fireGpioPwm.gate);
    pthread_mutex_lock(&g_fireGpioPwm.lock);
    pthread_mutex_unlock(&g_fireGpioPwm.gate);
}
static void fire_gpio_pwmUnlock(void) { pthread_mutex_unlock(&g_fireGpioPwm.lock); }
static void fire_gpio_pwmWake(uint64_t what) {
    ssize_t n = write(g_fireGpioPwm.wake, &what, sizeof what);
    (void)n;   /* (it cannot fail: the counter is far from full) */
}
/* (the lock is held) No edge any more, every line low. */
static void fire_gpio_pwmAllLow(void) {
    FireGpioPwmLine* l;
    g_fireGpioPwm.ended = 1;
    for (l = g_fireGpioPwm.all; l != NULL; l = l->all) fire_gpio_pwmListRemove(&g_fireGpioPwm.list, &l->pwm);
}

/* What was written into the eventfd since it was read last: a signal ends the process now as it would have without the handler, but with the lines low. */
static void fire_gpio_pwmHeard(void) {
    uint64_t got = 0;
    int sig, i, known = 0;
    if (read(g_fireGpioPwm.wake, &got, sizeof got) != (ssize_t)sizeof got || got >> 32 == 0) return;
    sig = (int)(got >> 32);
    for (i = 0; i < 4; i++) if (g_fireGpioPwmSignals[i] == sig) known = 1;
    if (!known) sig = SIGTERM;   /* (several at once were added up) */
    fire_gpio_pwmLock();
    fire_gpio_pwmAllLow();
    fire_gpio_pwmUnlock();
    signal(sig, SIG_DFL);
    kill(getpid(), sig);   /* (the thread has its signals blocked: another one takes it) */
}

static void* fire_gpio_pwmThread(void* arg) {
    (void)arg;
    prctl(PR_SET_TIMERSLACK, 1UL, 0UL, 0UL, 0UL);   /* (the kernel may wake a normal thread 50 us late otherwise) */
    {
        struct sched_param how;
        memset(&how, 0, sizeof how);
        how.sched_priority = sched_get_priority_min(SCHED_FIFO) + 9;
        pthread_setschedparam(pthread_self(), SCHED_FIFO, &how);   /* (not allowed: it stays a normal thread) */
    }
    fire_gpio_pwmLock();
    while (!g_fireGpioPwm.quit) {
        int64_t wait = -1, due = 0;
        fire_gpio_pwmRun(&g_fireGpioPwm.list, fire_gpio_pwmClock());
        if (g_fireGpioPwm.list.first != NULL) {
            due = g_fireGpioPwm.list.first->due;
            wait = due - fire_gpio_pwmClock();
            if (wait < 0) wait = 0;
        }
        fire_gpio_pwmUnlock();
        if (wait >= 0 && wait < FIRE_GPIO_PWM_SPIN) { while (fire_gpio_pwmClock() < due) { } }
        else {
            fd_set woken;   /* (pselect: nanoseconds as with ppoll, which is an extension of glibc) */
            struct timespec t;
            FD_ZERO(&woken);
            FD_SET(g_fireGpioPwm.wake, &woken);
            t.tv_sec = (time_t)(wait / 1000000000);
            t.tv_nsec = (long)(wait % 1000000000);
            if (pselect(g_fireGpioPwm.wake + 1, &woken, NULL, NULL, wait < 0 ? NULL : &t, NULL) > 0) fire_gpio_pwmHeard();
        }
        fire_gpio_pwmLock();
    }
    fire_gpio_pwmUnlock();
    return NULL;
}

static void fire_gpio_pwmOnSignal(int sig) {
    int e = errno;
    fire_gpio_pwmWake((uint64_t)sig << 32);
    errno = e;
}
static void fire_gpio_pwmSignals(int on) {
    int i;
    for (i = 0; i < 4; i++) {
        int sig = g_fireGpioPwmSignals[i];
        struct sigaction now;
        if (on) {
            g_fireGpioPwm.handled[i] = 0;
            if (sigaction(sig, NULL, &now) != 0 || (now.sa_flags & SA_SIGINFO) || now.sa_handler != SIG_DFL) continue;   /* (ignored, or somebody's own) */
            g_fireGpioPwm.before[i] = now;
            memset(&now, 0, sizeof now);
            now.sa_handler = fire_gpio_pwmOnSignal;
            now.sa_flags = SA_RESTART;
            sigemptyset(&now.sa_mask);
            g_fireGpioPwm.handled[i] = sigaction(sig, &now, NULL) == 0;
        } else if (g_fireGpioPwm.handled[i]) {
            g_fireGpioPwm.handled[i] = 0;
            if (sigaction(sig, NULL, &now) == 0 && !(now.sa_flags & SA_SIGINFO) && now.sa_handler == fire_gpio_pwmOnSignal) sigaction(sig, &g_fireGpioPwm.before[i], NULL);
        }
    }
}

/* Ends the thread (the lock is not held). */
static void fire_gpio_pwmEndThread(void) {
    if (!g_fireGpioPwm.running) return;
    fire_gpio_pwmSignals(0);
    fire_gpio_pwmLock();
    g_fireGpioPwm.quit = 1;
    fire_gpio_pwmUnlock();
    fire_gpio_pwmWake(1);
    pthread_join(g_fireGpioPwm.thread, NULL);
    g_fireGpioPwm.running = 0;
    fire_gpio_pwmHeard();   /* (a signal the thread did not get to; the eventfd stays open: a handler might be about to write to it) */
}
static void fire_gpio_pwmAtExit(void) {
    if (!g_fireGpioPwm.running) return;
    fire_gpio_pwmLock();
    fire_gpio_pwmAllLow();
    fire_gpio_pwmUnlock();
    fire_gpio_pwmEndThread();
}
static int fire_gpio_pwmBeginThread(void) {
    sigset_t all, before;
    int err;
    if (g_fireGpioPwm.ended) return ECANCELED;
    if (g_fireGpioPwm.running) return 0;
    if (!g_fireGpioPwm.atExit) {
        pthread_mutexattr_t how;   /* (a normal thread that holds the mutex is not held up while the real-time thread waits for it) */
        g_fireGpioPwm.wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (g_fireGpioPwm.wake < 0) return errno;
        if (g_fireGpioPwm.wake >= FD_SETSIZE) { close(g_fireGpioPwm.wake); return EMFILE; }
        pthread_mutexattr_init(&how);
        if (pthread_mutexattr_setprotocol(&how, PTHREAD_PRIO_INHERIT) == 0) {
            pthread_mutex_init(&g_fireGpioPwm.gate, &how);
            pthread_mutex_init(&g_fireGpioPwm.lock, &how);
        }
        pthread_mutexattr_destroy(&how);
        g_fireGpioPwm.atExit = 1;
        atexit(fire_gpio_pwmAtExit);
    }
    g_fireGpioPwm.quit = 0;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &before);
    err = pthread_create(&g_fireGpioPwm.thread, NULL, fire_gpio_pwmThread, NULL);
    pthread_sigmask(SIG_SETMASK, &before, NULL);
    if (err != 0) return err;
    g_fireGpioPwm.running = 1;
    fire_gpio_pwmSignals(1);
    return 0;
}

/* ---- the interface (fire_gpio_c.h) ---- */
static double fire_gpio_pwmMax(void) { return FIRE_GPIO_PWM_MAX; }

static int fire_gpio_pwmStart(FireGpioLine* line, double hz, FireGpioStatus* st) {
    FireGpioPwmLine* l = (FireGpioPwmLine*)calloc(1, sizeof(FireGpioPwmLine));
    int err;
    if (l == NULL) return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "Out of memory.");
    err = fire_gpio_pwmBeginThread();
    if (err != 0) { free(l); return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "The thread of the PWM: %s", strerror(err)); }
    l->pwm.line = line;
    fire_gpio_pwmLock();
    l->pwm.phase = fire_gpio_pwmNextPhase(&g_fireGpioPwm.list.phase);
    l->pwm.period = fire_gpio_pwmPeriod(FIRE_GPIO_PWM_TICKS, hz);
    l->all = g_fireGpioPwm.all;
    g_fireGpioPwm.all = l;
    fire_gpio_pwmUnlock();
    line->pwm = l;
    return fire_gpio_success(st);
}

static void fire_gpio_pwmSet(FireGpioLine* line, double hz, double duty) {
    uint32_t period = fire_gpio_pwmPeriod(FIRE_GPIO_PWM_TICKS, hz);
    const FireGpioPwm* first;
    fire_gpio_pwmLock();
    first = g_fireGpioPwm.list.first;
    if (!g_fireGpioPwm.ended) fire_gpio_pwmListPut(&g_fireGpioPwm.list, &line->pwm->pwm, period, fire_gpio_pwmHigh(period, duty), fire_gpio_pwmClock());
    first = g_fireGpioPwm.list.first != first ? g_fireGpioPwm.list.first : NULL;
    fire_gpio_pwmUnlock();
    if (first != NULL) fire_gpio_pwmWake(1);   /* (the next edge is another one than the thread sleeps for) */
}

static void fire_gpio_pwmStop(FireGpioLine* line) {
    FireGpioPwmLine* l = line->pwm;
    FireGpioPwmLine** at = &g_fireGpioPwm.all;
    int last;
    if (l == NULL) return;
    fire_gpio_pwmLock();
    fire_gpio_pwmListRemove(&g_fireGpioPwm.list, &l->pwm);
    while (*at != l) at = &(*at)->all;
    *at = l->all;
    last = g_fireGpioPwm.all == NULL;
    fire_gpio_pwmUnlock();
    line->pwm = NULL;
    free(l);
    if (last) fire_gpio_pwmEndThread();
}

#endif
