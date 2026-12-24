/* fire gpio package: the scheduler of the software PWM (docs/spec/GPIO_PWM.md), without a platform: which pin has its next edge when. It knows no clock and no
 * pins of its own - it is given the time ("ticks", whatever the platform counts in: nanoseconds, cycles) and says through FIRE_GPIO_PWM_LEVEL which line has a new
 * level. So one text serves the thread on Linux (fire_gpio_pwm_linux.h), the timer interrupts of the ESP32 and the ESP8266, the simulated chip of the bridge
 * and a test with a clock and lines of its own (tests/linkage/gpio-pwm).
 *
 * The platform defines before it includes this file (a platform without PWM defines nothing and gets only what the simulated chip needs):
 *   FIRE_GPIO_PWM_CODE        what stands before a function that may run in an interrupt (IRAM_ATTR on the ESP chips; default: nothing)
 *   FIRE_GPIO_PWM_LEVEL(p)    sets the line of the pin `p` to p->level (with it come the functions on the list of the running pins)
 *
 * What runs in an interrupt adds, subtracts and compares: no division, no floating point, no 64 bit shift, no `switch`, no call into the C library - on the ESP
 * chips these would be code or tables in the flash. Everything here is called with the lock of the platform held (a mutex, the interrupts masked). */
#ifndef FIRE_GPIO_PWM_H
#define FIRE_GPIO_PWM_H

#include <stddef.h>
#include <stdint.h>

#ifndef FIRE_GPIO_PWM_CODE
#define FIRE_GPIO_PWM_CODE
#endif

/* The lines of a pin with a duty between 0 and 100 % are `running`: high from `start`, low from start + high, the next period begins at start + period. With 0
 * and 100 % the level is constant and the pin has no edges. */
typedef struct FireGpioPwm {
    struct FireGpioPwm* next;       /* the running pins, the one with the earliest edge first */
    void* line;                     /* the platform's line */
    int64_t start;                  /* when the present period began */
    int64_t due;                    /* the next edge */
    uint32_t period, high;          /* what is in force, in ticks */
    uint32_t newPeriod, newHigh;    /* what counts from the next period on (`fresh`) */
    uint16_t phase;                 /* where its periods begin among those of the others (of 65536) */
    uint8_t fresh, running, falling, level;   /* falling: the next edge is the end of the pulse */
} FireGpioPwm;

/* The next edge of a running pin, at the time `now` (it was due at p->due: `now` is that or later). 1: it goes on, p->due is the edge after it; 0: the pin has a
 * constant level now.
 * Late edges: the periods stay where they are (what is late does not add up); a pulse that would have been over by the time it can begin gets its length from
 * there on - a small value must not vanish -, and a pin that is late by a whole period or more (a stopped program) begins anew: no edges are made up for. */
FIRE_GPIO_PWM_CODE static int fire_gpio_pwmEdge(FireGpioPwm* p, int64_t now) {
    if (p->falling) {
        p->falling = 0;
        p->level = 0;
        p->due = p->start + p->period;
        return 1;
    }
    p->start = p->due;
    if (now - p->start >= (int64_t)p->period) p->start = now;
    if (p->fresh) {   /* a new period: the new values count from here */
        p->fresh = 0;
        p->period = p->newPeriod;
        p->high = p->newHigh;
        if (p->high == 0 || p->high >= p->period) {
            p->level = p->high != 0;
            p->running = 0;
            return 0;
        }
    }
    p->level = 1;
    p->falling = 1;
    p->due = p->start + p->high;
    if (now - p->start >= (int64_t)(p->high >> 1) && now + p->high < p->start + (int64_t)p->period) p->due = now + p->high;
    return 1;
}

/* ---- from here on: the program's side, never an interrupt ---- */

/* The length of a period and of the pulse in ticks. */
static uint32_t fire_gpio_pwmPeriod(double ticksPerSecond, double hz) { return (uint32_t)(ticksPerSecond / hz + 0.5); }
static uint32_t fire_gpio_pwmHigh(uint32_t period, double duty) {
    uint32_t high;
    if (!(duty > 0)) return 0;
    if (duty >= 1) return period;
    high = (uint32_t)((double)period * duty + 0.5);
    if (high == 0) return 1;   /* (more than 0 and less than 100 % stays that) */
    return high >= period ? period - 1 : high;
}

/* New values of a pin. A running one takes them at the beginning of its next period. One with a constant level takes them at once: 1 - it has edges from now on
 * (its first period begins at p->due), 0 - it has none, and p->level is the level. `other` is a running pin with the same period (NULL: none): the periods begin
 * where the phases of the two say, so the pins do not all switch on together. */
static int fire_gpio_pwmPut(FireGpioPwm* p, uint32_t period, uint32_t high, const FireGpioPwm* other, int64_t now) {
    if (p->running) {
        p->newPeriod = period;
        p->newHigh = high;
        p->fresh = 1;
        return 1;
    }
    p->period = period;
    p->high = high;
    p->fresh = 0;
    if (high == 0 || high >= period) { p->level = high != 0; return 0; }
    p->running = 1;
    p->falling = 0;
    p->due = now;
    if (other != NULL) {
        p->due = (other->falling ? other->start : other->due) + (int64_t)(((uint64_t)period * (uint16_t)(p->phase - other->phase)) >> 16);
        while (p->due < now) p->due += period;
        while (p->due - (int64_t)period >= now) p->due -= period;
    }
    p->start = p->due;
    return 1;
}

/* The phase of the next pin: every one lies in the largest gap the ones before it left (steps of the golden section). */
static uint16_t fire_gpio_pwmNextPhase(uint16_t* last) { *last = (uint16_t)(*last + 40503u); return *last; }

#ifdef FIRE_GPIO_PWM_LEVEL
/* ---- the list of the running pins ---- */
typedef struct FireGpioPwmList { FireGpioPwm* first; uint16_t phase; } FireGpioPwmList;

/* Puts a pin where its edge belongs; edges of the same time keep their order. */
FIRE_GPIO_PWM_CODE static void fire_gpio_pwmInsert(FireGpioPwmList* list, FireGpioPwm* p) {
    FireGpioPwm** at = &list->first;
    while (*at != NULL && (*at)->due <= p->due) at = &(*at)->next;
    p->next = *at;
    *at = p;
}
/* Makes all edges that are due at `now`. The next one is due at list->first->due (NULL: there is none, nothing has to run). */
FIRE_GPIO_PWM_CODE static void fire_gpio_pwmRun(FireGpioPwmList* list, int64_t now) {
    FireGpioPwm* p;
    while ((p = list->first) != NULL && p->due <= now) {
        uint8_t before = p->level;
        list->first = p->next;
        if (fire_gpio_pwmEdge(p, now)) fire_gpio_pwmInsert(list, p);
        if (p->level != before) FIRE_GPIO_PWM_LEVEL(p);
    }
}
static void fire_gpio_pwmListPut(FireGpioPwmList* list, FireGpioPwm* p, uint32_t period, uint32_t high, int64_t now) {
    const FireGpioPwm* other = list->first;
    uint8_t before = p->level, was = p->running;
    while (other != NULL && other->period != period) other = other->next;
    if (fire_gpio_pwmPut(p, period, high, other, now)) { if (!was) fire_gpio_pwmInsert(list, p); }
    else if (p->level != before) FIRE_GPIO_PWM_LEVEL(p);
}
/* Takes the pin out: no edge comes any more, the line is low. */
static void fire_gpio_pwmListRemove(FireGpioPwmList* list, FireGpioPwm* p) {
    FireGpioPwm** at = &list->first;
    while (*at != NULL && *at != p) at = &(*at)->next;
    if (*at == p) *at = p->next;
    p->running = 0;
    p->level = 0;
    FIRE_GPIO_PWM_LEVEL(p);
}
#endif

#endif
