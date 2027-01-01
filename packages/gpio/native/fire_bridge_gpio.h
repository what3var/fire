/* fire native bridge "gpio" (C): the natives behind `#import "gpio"` (docs/networking/README.md, "Hardware"): digital pins - read, write, pull resistors, edge events. The
 * fire side (Gpio.Pin, Gpio.Board, Gpio.Sim - fire source) is the same in the VM and in a native build; this file is what its `__Gpio...` functions do.
 *
 * This file is the one implementation of the gpio natives, in C99 ("language": "c"): the native build puts it into the generated program, and the virtual
 * machine runs it in a shared library built from it (native/abi/fire_pkg_abi.h). The pins come with the package (fire_gpio_*; one file per platform, platformSources of gpio.fireproj,
 * see fire_gpio_c.h): the GPIO character device on a Linux board (Raspberry Pi, ...), ESP-IDF on an ESP32. Where there is no hardware the list of
 * chips is empty - but one chip is always there:
 *
 *   "sim"   32 simulated lines (0..31) that need no hardware: write an output, read it back, connect two lines with a wire (`SimWire`), drive an input from
 *           outside (`SimDrive`, as a button would), pull resistors and edge events behave as on the real thing. For tests, and to develop a program on a PC that
 *           later runs on the board.
 *
 * A pin is an integer handle in a table of this bridge (handles are not used again). Opening a pin claims nothing; the first `Configure` does (a second handle to
 * the same line then fails with Busy). Every function reports an error the same way: a result of -1/false/undefined and the code and message of this thread
 * (`__GpioLastError`, `__GpioLastErrorMessage`, the slot of the io bridge), from which the fire code throws a typed exception. Nothing waits: edges are collected
 * (the sim here, the driver or an interrupt on a board) and `PollEdge` hands them out one by one, the fire code sleeps between the questions. */
#ifndef FIRE_BRIDGE_GPIO_H
#define FIRE_BRIDGE_GPIO_H

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fire_gpio_c.h"

/* (the codes are those of the platform layer: FIRE_GPIO_E_*, the same numbers as Gpio.GpioException.code) */

static int64_t fire_gpiob_fail(int code, const char* message) {
    g_ioError.code = code;
    snprintf(g_ioError.message, sizeof g_ioError.message, "%s", message);
    return -1;
}
static int64_t fire_gpiob_failf(int code, const char* format, ...) {
    char text[176];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return fire_gpiob_fail(code, text);
}
static void fire_gpiob_ok(void) { g_ioError.code = 0; g_ioError.message[0] = 0; }
static int64_t fire_gpiob_failStatus(const FireGpioStatus* s) { return fire_gpiob_fail(s->code, s->message); }

/* ---- text ---------------------------------------------------------------------------------------------------------------------------------- */
/* A fire string as UTF-8 (malloc; the caller frees it; NULL when out of memory); a lone surrogate becomes U+FFFD. */
static char* fire_gpiob_utf8(Value v) {
    const Str* s;
    char* out;
    size_t n = 0;
    FireLen i;
    if (v.kind != K_String) { out = (char*)malloc(1); if (out) out[0] = 0; return out; }
    s = strOf(v);
    out = (char*)malloc(blockSize(1, s->length, 3));
    if (out == NULL) return NULL;
    for (i = 0; i < s->length; i++) {
        uint32_t c = s->data[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s->length && s->data[i + 1] >= 0xDC00 && s->data[i + 1] <= 0xDFFF) { c = 0x10000 + ((c - 0xD800) << 10) + (s->data[i + 1] - 0xDC00); i++; }
        else if (c >= 0xD800 && c <= 0xDFFF) c = 0xFFFD;
        if (c < 0x80) out[n++] = (char)c;
        else if (c < 0x800) { out[n++] = (char)(0xC0 | (c >> 6)); out[n++] = (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { out[n++] = (char)(0xE0 | (c >> 12)); out[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[n++] = (char)(0x80 | (c & 0x3F)); }
        else { out[n++] = (char)(0xF0 | (c >> 18)); out[n++] = (char)(0x80 | ((c >> 12) & 0x3F)); out[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[n++] = (char)(0x80 | (c & 0x3F)); }
    }
    out[n] = 0;
    return out;
}
/* (names and messages are ASCII or UTF-8 from the system; a byte above 127 becomes the Latin-1 character of the same number) */
static Value fire_gpiob_str8(const char* text, OwnList* list) {
    size_t n = strlen(text), i;
    Str* s = allocStr((FireLen)n, list);
    for (i = 0; i < n; i++) strChars(s)[i] = (fire_char16)(uint8_t)text[i];
    return StrV(s);
}

/* ---- the simulated chip ---------------------------------------------------------------------------------------------------------------------- */
enum { FIRE_GPIOB_SIM_LINES = 32, FIRE_GPIOB_EVENT_QUEUE = 16 };
enum { FIRE_GPIOB_D_INPUT = 0, FIRE_GPIOB_D_OUTPUT = 1, FIRE_GPIOB_D_DRAIN = 2 };   /* (DRAIN only from outside: an output whose 1 lets go of the line) */
#define FIRE_GPIOB_PULL_OHMS 45000.0   /* the pull resistors a chip has built in */
enum { FIRE_GPIOB_P_NONE = 0, FIRE_GPIOB_P_UP = 1, FIRE_GPIOB_P_DOWN = 2 };
enum { FIRE_GPIOB_E_NONE = 0, FIRE_GPIOB_E_RISING = 1, FIRE_GPIOB_E_FALLING = 2, FIRE_GPIOB_E_BOTH = 3 };

enum { FIRE_GPIOB_C_HIGH = 1, FIRE_GPIOB_C_OPEN = 2, FIRE_GPIOB_C_AGAINST = 4 };   /* (the level; nothing outside of the chip holds the line; it is stronger than the output) */

typedef struct FireGpioSimLine {
    int claimed;
    int configured;
    int direction;
    int pull;
    int edge;
    int drain;          /* an output with an open drain: 0 pulls low, 1 lets go */
    int fixedPull;      /* a pull resistor of the board, whatever the program sets up */
    double fixedOhms;
    int out;            /* the level an output drives */
    int drive;          /* the level somebody outside drives (-1 nobody) */
    int circuit;        /* what a circuit of the simulation does with it (-1: it is not linked; FIRE_GPIOB_C_*) */
    int64_t setUp;      /* when the program set it up or changed its output last, in the time of the link */
    int level;          /* the level on the line now (what a read gives) */
    int events[FIRE_GPIOB_EVENT_QUEUE];
    int64_t times[FIRE_GPIOB_EVENT_QUEUE];
    int head, count;
    FireGpioPwm* pwm;   /* the line is an output with PWM (NULL: it is not): `out` moves with the clock */
} FireGpioSimLine;
typedef struct FireGpioSim {
    FireGpioSimLine line[FIRE_GPIOB_SIM_LINES];
    unsigned char wire[FIRE_GPIOB_SIM_LINES][FIRE_GPIOB_SIM_LINES];
    uint32_t moved;     /* the lines the editor has to hear of (fire_gpiob_simTell) */
    int advancing;      /* the clock moves the PWM lines: nothing the program did */
#if defined(FIRE_LIBRARY) || defined(FIRE_SIM_HOST)
    unsigned char next[FIRE_SIM_RECORD];   /* the change of a circuit whose turn has not come (fire_gpiob_simHear), in `waits` */
    int waits;
    int64_t heardAt, heardDue;             /* the last one before it: when it was, when the program saw it - in the time of the link */
    int all;                               /* lockstep: the circuits have come to this moment, no change waits any longer */
    int64_t looked;                        /* when the program looked last */
#endif
} FireGpioSim;

/* (on the heap, made when it is first used: 8 KB that a program on a board - an ESP8266 has 80 KB of RAM - only pays for when it uses the chip "sim") */
static FireGpioSim* g_gpioSim = NULL;

/* The simulated chip as it starts: nothing open, no wires, nobody drives. */
static void fire_gpiob_simInit(FireGpioSim* s) {
    int i;
    memset(s, 0, sizeof *s);
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) s->line[i].drive = s->line[i].circuit = -1;
}
/* The simulated chip (NULL: out of memory - the error is set). A pin of the chip exists only after it was made: its functions need not check. */
static FireGpioSim* fire_gpiob_sim(void) {
    if (g_gpioSim == NULL) {
        g_gpioSim = (FireGpioSim*)malloc(sizeof *g_gpioSim);
        if (g_gpioSim == NULL) { fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory (the simulated chip)."); return NULL; }
        fire_gpiob_simInit(g_gpioSim);
    }
    return g_gpioSim;
}

/* The lines that are connected to `start` by wires (including itself). */
static int fire_gpiob_simNet(const FireGpioSim* s, int start, int* in) {
    int stack[FIRE_GPIOB_SIM_LINES], sp = 0, n = 0, i, b;
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) in[i] = 0;
    in[start] = 1;
    stack[sp++] = start;
    while (sp > 0) {
        int a = stack[--sp];
        n++;
        for (b = 0; b < FIRE_GPIOB_SIM_LINES; b++)
            if (s->wire[a][b] && !in[b]) { in[b] = 1; stack[sp++] = b; }
    }
    return n;
}
/* Does the line drive its net? An open drain only does while it is 0. */
static int fire_gpiob_simDrives(const FireGpioSimLine* l) { return l->configured && l->direction == FIRE_GPIOB_D_OUTPUT && !(l->drain && l->out); }
/* What pulls at the net, in siemens: the pull resistors of the program (not at an output that drives) and those of the board. */
static void fire_gpiob_simPulls(const FireGpioSim* s, const int* in, double* up, double* down) {
    int i;
    *up = *down = 0;
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) {
        const FireGpioSimLine* l = &s->line[i];
        if (!in[i]) continue;
        if (l->configured && l->pull != FIRE_GPIOB_P_NONE && !fire_gpiob_simDrives(l)) { if (l->pull == FIRE_GPIOB_P_UP) *up += 1 / FIRE_GPIOB_PULL_OHMS; else *down += 1 / FIRE_GPIOB_PULL_OHMS; }
        if (l->fixedPull != FIRE_GPIOB_P_NONE) { if (l->fixedPull == FIRE_GPIOB_P_UP) *up += 1 / l->fixedOhms; else *down += 1 / l->fixedOhms; }
    }
}
/* The level of the net `in`: an output wins (when two outputs disagree, low wins - as a pulled-down open line would) unless a circuit of the simulation is stronger, else the outside
 * drive, else the circuits (low wins), else the stronger pull (as strong as each other: low), else low. */
static int fire_gpiob_simLevelOf(const FireGpioSim* s, const int* in) {
    int anyOut = 0, high = 0, anyDrive = 0, driveHigh = 0, circuit = -1, against = -1, i;
    double up, down;
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) {
        const FireGpioSimLine* l;
        if (!in[i]) continue;
        l = &s->line[i];
        if (l->drive >= 0) { anyDrive = 1; if (l->drive) driveHigh = 1; }
        if (l->circuit >= 0 && (l->circuit & FIRE_GPIOB_C_AGAINST)) against = l->circuit & 1;
        else if (l->circuit >= 0 && !(l->circuit & FIRE_GPIOB_C_OPEN) && circuit != 0) circuit = l->circuit & 1;
        if (fire_gpiob_simDrives(l)) { anyOut = 1; if (l->out) high = 1; }
    }
    if (anyOut) {
        if (against >= 0) return against;
        for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) if (in[i] && fire_gpiob_simDrives(&s->line[i]) && !s->line[i].out) return 0;
        return high ? 1 : 0;
    }
    if (anyDrive) return driveHigh ? 1 : 0;
    if (circuit >= 0) return circuit;
    fire_gpiob_simPulls(s, in, &up, &down);
    return up > down * (1 + 1e-9);
}
/* The line has the level `lv` since `micros`; an input that watches for the change gets an event. */
static void fire_gpiob_simBecomes(FireGpioSimLine* l, int lv, int64_t micros) {
    int kind, at;
    if (lv == l->level) return;
    l->level = lv;
    if (!g_gpioSim->advancing) g_gpioSim->moved |= (uint32_t)1 << (int)(l - g_gpioSim->line);
    if (!l->configured || l->direction != FIRE_GPIOB_D_INPUT) return;
    kind = lv ? FIRE_GPIOB_E_RISING : FIRE_GPIOB_E_FALLING;
    if (!(l->edge & kind)) return;
    if (l->count == FIRE_GPIOB_EVENT_QUEUE) { l->head = (l->head + 1) % FIRE_GPIOB_EVENT_QUEUE; l->count--; }   /* the oldest is lost when nobody asks */
    at = (l->head + l->count) % FIRE_GPIOB_EVENT_QUEUE;
    l->events[at] = kind;
    l->times[at] = micros;
    l->count++;
}
/* Computes the level of every line again; every input that watches for the change gets an event. */
static void fire_gpiob_simSettleAt(FireGpioSim* s, int64_t now) {
    int in[FIRE_GPIOB_SIM_LINES];
    int i;
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) {
        fire_gpiob_simNet(s, i, in);
        fire_gpiob_simBecomes(&s->line[i], fire_gpiob_simLevelOf(s, in), now);
    }
}

static void fire_gpiob_simSettle(FireGpioSim* s) { fire_gpiob_simSettleAt(s, fire_gpio_nowMicros()); }

/* ---- the pins -------------------------------------------------------------------------------------------------------------------------------- */
typedef struct FireGpioPin {
    int isSim;
    int simLine;
    FireGpioLine* line;
    char* chip;
    int number;
    int configured;
    int direction;
    int64_t lastMicros;
    struct FireGpioPinPwm* pwm;   /* the pin has PWM (NULL: it has none) */
} FireGpioPin;

/* The software PWM (below) as the other functions reach it: made when the program uses PWM for the first time. A program without PWM has this pointer and nothing
 * else of it - its natives, the scheduler and the interrupt of a board are not linked. */
typedef struct FireGpioPwmProgram {
    double hz;                                            /* the frequency of the program */
    struct FireGpioPwmChip* chips;                        /* ... of the chips that have one */
    uint16_t simPhase;
    void (*advance)(FireGpioSim* s);                      /* the PWM lines of the simulated chip, up to now */
    void (*write)(FireGpioPin* p, double duty);           /* a new duty */
    void (*stop)(FireGpioPin* p);                         /* ends the PWM of the pin: its line is low */
    void (*report)(char* text, size_t size);              /* fire_gpio_SimPwmReport */
    void (*forget)(struct FireGpioPwmProgram* program);   /* the program has ended */
} FireGpioPwmProgram;
static FireGpioPwmProgram* g_gpioPwm = NULL;

/* What spark hears of the simulated chip while a line has PWM: `#<levels> 17=25% 18=7.5%` - a line with PWM, its own or through a wire, counts as high unless its duty
 * is 0. "": no line has PWM. (In C and behind the pointer, so a program without PWM does not carry it.) */
static Value fire_gpio_SimPwmReport(OwnList* list) {
    char text[352];
    text[0] = 0;
    if (g_gpioPwm != NULL && g_gpioSim != NULL) g_gpioPwm->report(text, sizeof text);
    return fire_gpiob_str8(text, list);
}

/* The simulated chip before it is looked at or changed: a PWM line has moved on meanwhile. */
static void fire_gpiob_simHear(void);
static void fire_gpiob_simNow(void) {
    if (g_gpioPwm != NULL && g_gpioSim != NULL) g_gpioPwm->advance(g_gpioSim);
    fire_gpiob_simHear();
}

/* ---- what the editor hears of the simulated chip: the link of a program that is debugged (native/abi/fire_sim_link.h). One record for a line that changed - how it is set
 * up, what drives it, its PWM, its level; never a single edge of a PWM. The host puts the time on it. Without the link nothing happens. ---- */
#if defined(FIRE_LIBRARY) || defined(FIRE_SIM_HOST)
static int g_gpioLinked = -1;   /* -1: not asked yet */
static unsigned char g_gpioTold[FIRE_GPIOB_SIM_LINES][FIRE_SIM_RECORD];
static const fire_host* fire_gpiob_linkHost(void) {
#ifdef FIRE_LIBRARY
    const fire_host* host = libraryHost();
#else
    const fire_host* host = fire_simHost();   /* (a native debug build: the runtime has the link) */
#endif
    if (g_gpioLinked < 0) {
        g_gpioLinked = host != NULL && host->size >= (int32_t)(offsetof(fire_host, sim_send) + sizeof host->sim_send) && host->sim_send != NULL && host->sim_send(NULL, 0) != 0;
        memset(g_gpioTold, 0, sizeof g_gpioTold);
    }
    return g_gpioLinked ? host : NULL;
}
static void fire_gpiob_put32(unsigned char* p, uint32_t v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static void fire_gpiob_linkPwm(int line, double* hz, double* duty);
/* `line` (-1: none) and every line whose level moved. */
static void fire_gpiob_simTell(int line) {
    FireGpioSim* s = g_gpioSim;
    const fire_host* host;
    uint32_t moved;
    int i;
    if (s == NULL) return;
    moved = s->moved | (line >= 0 ? (uint32_t)1 << line : 0);
    s->moved = 0;
    if (moved == 0 || (host = fire_gpiob_linkHost()) == NULL) return;
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) {
        const FireGpioSimLine* l = &s->line[i];
        unsigned char r[FIRE_SIM_RECORD];
        double hz = 0, duty = 0;
        int level = l->level;
        if (!(moved >> i & 1)) continue;
        memset(r, 0, sizeof r);
        fire_gpiob_linkPwm(i, &hz, &duty);
        if (hz > 0) level = duty > 0;
        r[0] = FIRE_SIM_LINE;
        r[1] = FIRE_SIM_GPIO;
        r[2] = (unsigned char)i;
        r[3] = (unsigned char)(!l->configured ? 0 : l->direction == FIRE_GPIOB_D_INPUT ? 1 : l->drain ? 3 : l->pwm != NULL ? 4 : 2);
        r[4] = (unsigned char)((l->pwm != NULL ? duty > 0 : l->out != 0) | (level ? 2 : 0));
        r[5] = (unsigned char)(l->configured && r[3] != 2 && r[3] != 4 ? l->pull : 0);
        fire_gpiob_put32(r + 16, (uint32_t)(hz * 1000 + 0.5));
        fire_gpiob_put32(r + 20, (uint32_t)(duty * 1e9 + 0.5));
        if (memcmp(r, g_gpioTold[i], sizeof r) == 0) continue;
        memcpy(g_gpioTold[i], r, sizeof r);
        host->sim_send(r, (int32_t)sizeof r);
    }
}
/* What the circuits of the simulation did with the lines since the last look: every change at the moment it had (an edge gets that time, not the one of the look). What was so before the
 * program set the line up is its state, no edge.
 * Changes come in batches, a frame of the editor at a time. Those that follow each other fast (less than FIRE_GPIOB_BURST) keep their distance, so that a program that reads the line
 * again and again sees every one of them - the contacts of a rotary encoder, one that bounces -; no change waits longer than FIRE_GPIOB_BEHIND after it was. */
enum { FIRE_GPIOB_BURST = 20000, FIRE_GPIOB_BEHIND = 100000 };   /* microseconds */
static int64_t fire_gpiob_simWhen(const unsigned char* r) {
    int64_t at = 0;
    int i;
    for (i = 7; i >= 0; i--) at = (int64_t)((uint64_t)at << 8 | r[8 + i]);
    return at;
}
static void fire_gpiob_simHear(void) {
    FireGpioSim* s = g_gpioSim;
    const fire_host* host;
    const unsigned char* r;
    int64_t now, came;
    if (s == NULL || (host = fire_gpiob_linkHost()) == NULL) return;
    if (host->size < (int32_t)(offsetof(fire_host, sim_now) + sizeof host->sim_now) || host->sim_take == NULL || host->sim_now == NULL) return;
    now = host->sim_now();
    came = now - s->looked < FIRE_GPIOB_BURST ? now : s->looked;   /* (a program that looks seldom sees all of a batch at once) */
    s->looked = now;
    r = s->next;
    while (s->waits || host->sim_take(FIRE_SIM_GPIO, s->next, (int32_t)sizeof s->next) == 1) {
        FireGpioSimLine* l;
        int64_t at = fire_gpiob_simWhen(r), due = at > came ? at : came;
        int edge, circuit = r[4] & (FIRE_SIM_HIGH | FIRE_SIM_OPEN | FIRE_SIM_AGAINST);
        int64_t next = s->heardDue + (at > s->heardAt ? at - s->heardAt : 0);
        if (at - s->heardAt < FIRE_GPIOB_BURST && due < next) due = next < at + FIRE_GPIOB_BEHIND ? next : at + FIRE_GPIOB_BEHIND;
        s->waits = due > now && !s->all;
        if (s->waits) break;
        s->heardAt = at;
        s->heardDue = came == now ? now : due;
        if (r[0] != FIRE_SIM_INPUT || r[2] >= FIRE_GPIOB_SIM_LINES) continue;
        l = &s->line[r[2]];
        if (r[4] & FIRE_SIM_GONE) circuit = -1;
        else if ((circuit & FIRE_GPIOB_C_AGAINST) && at < l->setUp) continue;   /* (against what it drove before) */
        edge = l->edge;
        if (l->circuit < 0 || at < l->setUp) l->edge = 0;
        l->circuit = circuit;
        at = fire_gpio_nowMicros() - (host->sim_now() - at);
        fire_gpiob_simSettleAt(s, at);
        l->edge = edge;
    }
    s->all = 0;
    fire_gpiob_simTell(-1);   /* (the editor shows the level the program sees) */
}
/* The program looks at the line: an input that is linked to a circuit waits for it first, if there is lockstep. */
static void fire_gpiob_simReach(const FireGpioSimLine* l) {
    const fire_host* host;
    if (l->circuit < 0 || (l->direction != FIRE_GPIOB_D_INPUT && !(l->drain && l->out))) return;
    host = fire_gpiob_linkHost();
    if (host == NULL || host->size < (int32_t)(offsetof(fire_host, sim_reach) + sizeof host->sim_reach) || host->sim_reach == NULL) return;
    if (host->sim_reach()) g_gpioSim->all = 1;
}
/* The program set the line up or changed its output: a circuit that was stronger than it has to say so again. */
static void fire_gpiob_simSetUp(FireGpioSimLine* l) {
    const fire_host* host = fire_gpiob_linkHost();
    if (host == NULL || host->size < (int32_t)(offsetof(fire_host, sim_now) + sizeof host->sim_now) || host->sim_now == NULL) return;
    l->setUp = host->sim_now();
    if (l->circuit >= 0 && (l->circuit & FIRE_GPIOB_C_AGAINST)) l->circuit = FIRE_GPIOB_C_OPEN;
}
static Value fire_gpio_SimLinked(void) { return Int(fire_gpiob_linkHost() != NULL ? 1 : 0); }
#else
static void fire_gpiob_simHear(void) { }
static void fire_gpiob_simSetUp(FireGpioSimLine* l) { (void)l; }
static void fire_gpiob_simTell(int line) { (void)line; }
#define fire_gpiob_simReach(l) ((void)0)
static Value fire_gpio_SimLinked(void) { return Int(0); }
#endif

static void fire_gpiob_release(FireGpioPin* p) {
    if (p == NULL) return;
    if (p->pwm != NULL) g_gpioPwm->stop(p);
    if (p->isSim) {
        FireGpioSimLine* l = &g_gpioSim->line[p->simLine];
        fire_gpiob_simNow();
        if (p->configured) {
            l->claimed = 0;
            l->configured = 0;
            l->count = 0;
            fire_gpiob_simSettle(fire_gpiob_sim());
            fire_gpiob_simTell(p->simLine);
        }
    } else if (p->line) fire_gpio_closeLine(p->line);
    free(p->chip);
    free(p);
}

/* The open pins; the handle is the index (0 is not used). */
static FireGpioPin** g_gpioPins = NULL;
static size_t g_gpioPinCount = 1, g_gpioPinCap = 0;

/* The program has ended (the library for the VM stays loaded for the next one): gives the pins back and resets the simulated chip. */
static void fire_gpio_reset(void) {
    size_t i;
    for (i = 1; i < g_gpioPinCount; i++) {
        fire_gpiob_release(g_gpioPins[i]);
        g_gpioPins[i] = NULL;
    }
    if (g_gpioSim != NULL) fire_gpiob_simInit(g_gpioSim);
    if (g_gpioPwm != NULL) g_gpioPwm->forget(g_gpioPwm);
#if defined(FIRE_LIBRARY) || defined(FIRE_SIM_HOST)
    g_gpioLinked = -1;
#endif
}

/* Puts a pin into the table: the handle (-1: out of memory, the pin is released). */
static int64_t fire_gpiob_add(FireGpioPin* p) {
    if (g_gpioPinCount >= g_gpioPinCap) {
        size_t cap = g_gpioPinCap ? g_gpioPinCap * 2 : 16;
        FireGpioPin** grown = (FireGpioPin**)realloc(g_gpioPins, sizeof(FireGpioPin*) * cap);
        if (grown == NULL) { fire_gpiob_release(p); return fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory."); }
        if (g_gpioPinCap == 0) grown[0] = NULL;
        g_gpioPins = grown;
        g_gpioPinCap = cap;
    }
    g_gpioPins[g_gpioPinCount] = p;
    return (int64_t)g_gpioPinCount++;
}
static FireGpioPin* fire_gpiob_find(Value h) {
    int64_t i = h.i;
    if (i > 0 && (size_t)i < g_gpioPinCount && g_gpioPins[i] != NULL) return g_gpioPins[i];
    fire_gpiob_fail(FIRE_GPIO_E_INVALID_HANDLE, "Invalid or already closed pin handle.");
    return NULL;
}
static FireGpioPin* fire_gpiob_findConfigured(Value h) {
    FireGpioPin* p = fire_gpiob_find(h);
    if (p == NULL) return NULL;
    if (!p->configured) { fire_gpiob_fail(FIRE_GPIO_E_INVALID_ARGUMENT, "The pin is not set up yet (call Input or Output first)."); return NULL; }
    return p;
}
/* "sim" first, then the chips of the hardware: `hardware` is filled (the caller frees it); 0 with the error set when the platform cannot list them. */
static int fire_gpiob_hardware(FireGpioList* hardware) {
    FireGpioStatus st;
    hardware->items = NULL;
    hardware->count = hardware->cap = 0;
    if (!fire_gpio_chips(hardware, &st)) { fire_gpio_listFree(hardware); fire_gpiob_failStatus(&st); return 0; }
    return 1;
}

/* ---- natives --------------------------------------------------------------------------------------------------------------------------------- */
static Value fire_gpio_LastError(void) { return Int(g_ioError.code); }
static Value fire_gpio_LastErrorMessage(OwnList* list) { return fire_gpiob_str8(g_ioError.message, list); }
static Value fire_gpio_OpenCount(void) {
    int64_t n = 0;
    size_t i;
    for (i = 1; i < g_gpioPinCount; i++) if (g_gpioPins[i] != NULL) n++;
    return Int(n);
}
/* 1 if this machine has GPIO hardware (a driver for it and at least one chip; the simulated chip is there anyway), else 0. */
static Value fire_gpio_Supported(void) {
    FireGpioList hardware = { NULL, 0, 0 };
    FireGpioStatus st;
    int yes = 0;
    fire_gpiob_ok();
    if (fire_gpio_supported()) yes = fire_gpio_chips(&hardware, &st) && hardware.count > 0;
    fire_gpio_listFree(&hardware);
    return Int(yes ? 1 : 0);
}

/* The chips: "sim" first, then those of the hardware. */
static Value fire_gpio_Chips(OwnList* list) {
    FireGpioList hardware;
    Arr* a;
    size_t i;
    if (!fire_gpiob_hardware(&hardware)) return Undef();
    fire_gpiob_ok();
    a = allocArr((FireLen)(hardware.count + 1), list);
    arrItems(a)[0] = fire_gpiob_str8("sim", list);
    retain(arrItems(a)[0]);
    for (i = 0; i < hardware.count; i++) { arrItems(a)[i + 1] = fire_gpiob_str8(hardware.items[i], list); retain(arrItems(a)[i + 1]); }
    fire_gpio_listFree(&hardware);
    return ArrV(a);
}

static Value fire_gpio_Open(Value chip, Value number) {
    FireGpioPin* p;
    char* name = fire_gpiob_utf8(chip);
    if (name == NULL) return Int(fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory."));
    if (number.i < 0 || number.i > 100000) { free(name); return Int(fire_gpiob_failf(FIRE_GPIO_E_INVALID_ARGUMENT, "Invalid line number %lld.", (long long)number.i)); }
    p = (FireGpioPin*)calloc(1, sizeof(FireGpioPin));
    if (p == NULL) { free(name); return Int(fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory.")); }
    p->chip = name;
    p->number = (int)number.i;
    if (strcmp(name, "sim") == 0) {
        if (number.i >= FIRE_GPIOB_SIM_LINES) {
            fire_gpiob_release(p);
            return Int(fire_gpiob_failf(FIRE_GPIO_E_NOT_FOUND, "The simulated chip has the lines 0..%d, not %lld.", FIRE_GPIOB_SIM_LINES - 1, (long long)number.i));
        }
        if (fire_gpiob_sim() == NULL) { fire_gpiob_release(p); return Int(-1); }
        p->isSim = 1;
        p->simLine = (int)number.i;
    } else {
        FireGpioStatus st;
        p->line = fire_gpio_openLine(name, (int)number.i, &st);
        if (p->line == NULL) { fire_gpiob_release(p); return Int(fire_gpiob_failStatus(&st)); }
    }
    {
        int64_t handle = fire_gpiob_add(p);
        if (handle < 0) return Int(-1);
        fire_gpiob_ok();
        return Int(handle);
    }
}

/* Sets the pin up: direction 0 input / 1 output / 2 output with an open drain, pull 0 none / 1 up / 2 down, edge 0 none / 1 rising / 2 falling / 3 both (inputs), value: the level an output
 * starts with. true, or false on an error. */
static Value fire_gpio_Configure(Value h, Value direction, Value pull, Value edge, Value value) {
    FireGpioPin* p = fire_gpiob_find(h);
    int v, drain = direction.i == FIRE_GPIOB_D_DRAIN;
    if (p == NULL) return Bool(false);
    if (direction.i < 0 || direction.i > 2 || pull.i < 0 || pull.i > 2 || edge.i < 0 || edge.i > 3) { fire_gpiob_fail(FIRE_GPIO_E_INVALID_ARGUMENT, "Invalid direction, pull or edge."); return Bool(false); }
    v = value.i != 0 ? 1 : 0;
    if (p->pwm != NULL) g_gpioPwm->stop(p);
    if (p->isSim) {
        FireGpioSimLine* l = &fire_gpiob_sim()->line[p->simLine];
        fire_gpiob_simNow();
        if (!p->configured && l->claimed) { fire_gpiob_failf(FIRE_GPIO_E_BUSY, "Line %d of the chip sim is already in use.", p->simLine); return Bool(false); }
        if (!p->configured) { l->claimed = 1; l->count = 0; }
        l->configured = 1;
        l->direction = drain ? FIRE_GPIOB_D_OUTPUT : (int)direction.i;
        l->drain = drain;
        l->pull = (int)pull.i;
        l->edge = direction.i == FIRE_GPIOB_D_INPUT ? (int)edge.i : 0;
        l->out = v;
        fire_gpiob_simSetUp(l);
        fire_gpiob_simSettle(fire_gpiob_sim());
        if (direction.i == FIRE_GPIOB_D_INPUT) l->count = 0;   /* what happened while setting up is not an edge */
        fire_gpiob_simTell(p->simLine);
    } else {
        FireGpioStatus st;
        if (!fire_gpio_configure(p->line, (int)direction.i, (int)pull.i, (int)edge.i, v, &st)) { fire_gpiob_failStatus(&st); return Bool(false); }
    }
    p->configured = 1;
    p->direction = drain ? FIRE_GPIOB_D_OUTPUT : (int)direction.i;
    fire_gpiob_ok();
    return Bool(true);
}

/* The level of the pin: 0 or 1; -1 on an error. */
static Value fire_gpio_Read(Value h) {
    FireGpioPin* p = fire_gpiob_findConfigured(h);
    FireGpioStatus st;
    int v = 0;
    if (p == NULL) return Int(-1);
    if (p->isSim) { fire_gpiob_simReach(&fire_gpiob_sim()->line[p->simLine]); fire_gpiob_simNow(); fire_gpiob_ok(); return Int(fire_gpiob_sim()->line[p->simLine].level); }
    if (!fire_gpio_read(p->line, &v, &st)) return Int(fire_gpiob_failStatus(&st));
    fire_gpiob_ok();
    return Int(v ? 1 : 0);
}

static Value fire_gpio_Write(Value h, Value value) {
    FireGpioPin* p = fire_gpiob_findConfigured(h);
    int v;
    if (p == NULL) return Bool(false);
    if (p->direction != FIRE_GPIOB_D_OUTPUT) { fire_gpiob_fail(FIRE_GPIO_E_INVALID_ARGUMENT, "The pin is an input: it cannot be written."); return Bool(false); }
    v = value.i != 0 ? 1 : 0;
    if (p->pwm != NULL) g_gpioPwm->write(p, v);   /* (100 % or 0) */
    else if (p->isSim) {
        fire_gpiob_simNow();
        if (fire_gpiob_sim()->line[p->simLine].out != v) fire_gpiob_simSetUp(&fire_gpiob_sim()->line[p->simLine]);
        fire_gpiob_sim()->line[p->simLine].out = v;
        fire_gpiob_simSettle(fire_gpiob_sim());
        fire_gpiob_simTell(p->simLine);
    } else {
        FireGpioStatus st;
        if (!fire_gpio_write(p->line, v, &st)) { fire_gpiob_failStatus(&st); return Bool(false); }
    }
    fire_gpiob_ok();
    return Bool(true);
}

/* The next edge since the last question, without waiting: 0 none, 1 rising, 2 falling; -1 on an error. `EdgeTime` then says when it happened. */
static Value fire_gpio_PollEdge(Value h) {
    FireGpioPin* p = fire_gpiob_findConfigured(h);
    int event = 0;
    int64_t micros = 0;
    if (p == NULL) return Int(-1);
    if (p->direction != FIRE_GPIOB_D_INPUT) return Int(fire_gpiob_fail(FIRE_GPIO_E_INVALID_ARGUMENT, "The pin is an output: it has no edges."));
    if (p->isSim) {
        FireGpioSimLine* l = &fire_gpiob_sim()->line[p->simLine];
        if (l->count == 0) fire_gpiob_simReach(l);
        fire_gpiob_simNow();
        if (l->count > 0) {
            event = l->events[l->head];
            micros = l->times[l->head];
            l->head = (l->head + 1) % FIRE_GPIOB_EVENT_QUEUE;
            l->count--;
        }
    } else {
        FireGpioStatus st;
        if (!fire_gpio_pollEdge(p->line, &event, &micros, &st)) return Int(fire_gpiob_failStatus(&st));
    }
    if (event != 0) p->lastMicros = micros;
    fire_gpiob_ok();
    return Int(event);
}

/* When the last edge that `PollEdge` handed out happened (microseconds of a clock that only goes forward). */
static Value fire_gpio_EdgeTime(Value h) {
    FireGpioPin* p = fire_gpiob_find(h);
    if (p == NULL) return Int(-1);
    fire_gpiob_ok();
    return Int(p->lastMicros);
}

static Value fire_gpio_Close(Value h) {
    int64_t i = h.i;
    if (i <= 0 || (size_t)i >= g_gpioPinCount || g_gpioPins[i] == NULL) { fire_gpiob_fail(FIRE_GPIO_E_INVALID_HANDLE, "Invalid or already closed pin handle."); return Bool(false); }
    fire_gpiob_release(g_gpioPins[i]);
    g_gpioPins[i] = NULL;
    fire_gpiob_ok();
    return Bool(true);
}

/* ---- the simulated chip from the outside ----------------------------------------------------------------------------------------------------- */
/* (and the chip is made: 0 when there is no memory for it) */
static int fire_gpiob_simLine(int64_t n) {
    if (n < 0 || n >= FIRE_GPIOB_SIM_LINES) { fire_gpiob_failf(FIRE_GPIO_E_NOT_FOUND, "The simulated chip has the lines 0..%d, not %lld.", FIRE_GPIOB_SIM_LINES - 1, (long long)n); return 0; }
    return fire_gpiob_sim() != NULL;
}
/* Connects two lines of the simulated chip by a wire (what one drives, the other sees). */
static Value fire_gpio_SimWire(Value a, Value b) {
    FireGpioSim* s;
    if (!fire_gpiob_simLine(a.i) || !fire_gpiob_simLine(b.i)) return Bool(false);
    if (a.i == b.i) { fire_gpiob_fail(FIRE_GPIO_E_INVALID_ARGUMENT, "A line cannot be wired to itself."); return Bool(false); }
    s = fire_gpiob_sim();
    fire_gpiob_simNow();
    s->wire[a.i][b.i] = s->wire[b.i][a.i] = 1;
    fire_gpiob_simSettle(s);
    fire_gpiob_simTell(-1);
    fire_gpiob_ok();
    return Bool(true);
}
static Value fire_gpio_SimUnwire(Value a, Value b) {
    FireGpioSim* s;
    if (!fire_gpiob_simLine(a.i) || !fire_gpiob_simLine(b.i)) return Bool(false);
    s = fire_gpiob_sim();
    fire_gpiob_simNow();
    s->wire[a.i][b.i] = s->wire[b.i][a.i] = 0;
    fire_gpiob_simSettle(s);
    fire_gpiob_simTell(-1);
    fire_gpiob_ok();
    return Bool(true);
}
/* Drives a line of the simulated chip from outside (a button, a sensor): 0 or 1, -1 lets go. */
static Value fire_gpio_SimDrive(Value line, Value value) {
    FireGpioSim* s;
    if (!fire_gpiob_simLine(line.i)) return Bool(false);
    s = fire_gpiob_sim();
    fire_gpiob_simNow();
    s->line[line.i].drive = value.i < 0 ? -1 : (value.i != 0 ? 1 : 0);
    fire_gpiob_simSettle(s);
    fire_gpiob_simTell(-1);
    fire_gpiob_ok();
    return Bool(true);
}
/* The level on a line of the simulated chip, whoever drives it (it can be looked at without opening the line). */
static Value fire_gpio_SimLevel(Value line) {
    if (!fire_gpiob_simLine(line.i)) return Int(-1);
    fire_gpiob_simNow();
    fire_gpiob_ok();
    return Int(fire_gpiob_sim()->line[line.i].level);
}
/* What the program drives on a line of the simulated chip: 0 or 1 while it is an output of the program, -1 while it is not (an input, an open drain that lets go, or not open). */
static Value fire_gpio_SimOutput(Value line) {
    const FireGpioSimLine* l;
    if (!fire_gpiob_simLine(line.i)) return Int(-2);
    fire_gpiob_simNow();
    fire_gpiob_ok();
    l = &fire_gpiob_sim()->line[line.i];
    if (!fire_gpiob_simDrives(l)) return Int(-1);
    return Int(l->out ? 1 : 0);
}
/* A pull resistor of the board at a line of the simulated chip: 0 none, 1 up, 2 down, and its ohms. */
static Value fire_gpio_SimPull(Value line, Value pull, Value ohms) {
    FireGpioSim* s;
    double r = ohms.kind == K_Float ? (double)ohms.f : (double)ohms.i;
    if (!fire_gpiob_simLine(line.i)) return Bool(false);
    if (pull.i < 0 || pull.i > 2 || (pull.i != 0 && !(r > 0))) { fire_gpiob_fail(FIRE_GPIO_E_INVALID_ARGUMENT, "A pull resistor needs a resistance above 0."); return Bool(false); }
    s = fire_gpiob_sim();
    fire_gpiob_simNow();
    s->line[line.i].fixedPull = (int)pull.i;
    s->line[line.i].fixedOhms = r;
    fire_gpiob_simSettle(s);
    fire_gpiob_simTell(-1);
    fire_gpiob_ok();
    return Bool(true);
}
/* What a line of the simulated chip pulls at its net itself, in siemens (Circuits.GpioLine): `what` 0 up, 1 down - the resistor of the program and that of the board. */
static Value fire_gpio_SimPullOf(Value line, Value what) {
    int in[FIRE_GPIOB_SIM_LINES] = { 0 };
    double up, down;
    if (!fire_gpiob_simLine(line.i)) return Undef();
    in[line.i] = 1;
    fire_gpiob_simPulls(fire_gpiob_sim(), in, &up, &down);
    fire_gpiob_ok();
    return Float((Real)(what.i == 0 ? up : down));
}
/* 1: nothing drives the line (nor what it is wired to), and no resistor pulls at it: a real one would read anything. */
static Value fire_gpio_SimFloating(Value line) {
    int in[FIRE_GPIOB_SIM_LINES], i;
    const FireGpioSim* s;
    double up, down;
    if (!fire_gpiob_simLine(line.i)) return Int(-1);
    s = fire_gpiob_sim();
    fire_gpiob_simNow();
    fire_gpiob_simNet(s, (int)line.i, in);
    fire_gpiob_ok();
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) if (in[i] && (s->line[i].drive >= 0 || (s->line[i].circuit >= 0 && !(s->line[i].circuit & FIRE_GPIOB_C_OPEN)) || fire_gpiob_simDrives(&s->line[i]))) return Int(0);
    fire_gpiob_simPulls(s, in, &up, &down);
    return Int(up == 0 && down == 0 ? 1 : 0);
}
/* Takes all wires, drives and the resistors of the board away (the pins that are open stay open). */
static Value fire_gpio_SimReset(void) {
    FireGpioSim* s = g_gpioSim;
    int i, j;
    fire_gpiob_ok();
    if (s == NULL) return Bool(true);   /* (not made yet: nothing to take away) */
    fire_gpiob_simNow();
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) {
        s->line[i].drive = -1;
        s->line[i].fixedPull = FIRE_GPIOB_P_NONE;
        for (j = 0; j < FIRE_GPIOB_SIM_LINES; j++) s->wire[i][j] = 0;
    }
    fire_gpiob_simSettle(s);
    fire_gpiob_simTell(-1);
    fire_gpiob_ok();
    return Bool(true);
}

/* ---- software PWM ------------------------------------------------------------------------------------------------------------------------------- */
/* docs/spec/GPIO_PWM.md. The lines of a board are driven by the platform (fire_gpio_pwmStart/Set/Stop, fire_gpio_c.h); those of the simulated chip by nobody: where
 * their edges were is computed when somebody looks (the same edges, fire_gpio_pwm.h, in nanoseconds of the clock). The frequencies are kept here: what a pin has
 * itself, else its chip, else the program. */
enum { FIRE_GPIOB_PWM_MAX = 5000 };   /* the highest frequency anywhere (and of the simulated chip) */
#define FIRE_GPIOB_PWM_START 200.0    /* the program's before it sets one */
#define FIRE_GPIOB_PWM_TICKS 1000000000.0

typedef struct FireGpioPinPwm {
    double hz;        /* the pin's own frequency (0: it has none) */
    double inForce;   /* the one that counts */
    double duty;
    FireGpioPwm sim;  /* a line of the simulated chip */
} FireGpioPinPwm;
typedef struct FireGpioPwmChip { struct FireGpioPwmChip* next; double hz; char name[1]; } FireGpioPwmChip;

static int fire_gpiob_simWatched(const FireGpioSim* s, const int* in) {
    int i;
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++)
        if (in[i] && s->line[i].configured && s->line[i].direction == FIRE_GPIOB_D_INPUT && s->line[i].edge != 0) return 1;
    return 0;
}
/* A running line of the simulated chip as it is at `t`, without its edges up to there one by one: whole periods are skipped. */
static void fire_gpiob_simJump(FireGpioPwm* p, int64_t t) {
    while (p->running && p->due <= t && (p->falling || p->fresh)) fire_gpio_pwmEdge(p, p->due);
    if (!p->running || p->due > t) return;
    p->due += (t - p->due) / (int64_t)p->period * (int64_t)p->period;
    while (p->due <= t) fire_gpio_pwmEdge(p, p->due);
}
/* The PWM lines up to now. Lines that are wired together are one net: with an input in it that watches for edges the edges are made one after the other, with the
 * time each one had (only the last ones: an input keeps no more than FIRE_GPIOB_EVENT_QUEUE), else only what the level is now matters. */
static void fire_gpiob_simAdvance(FireGpioSim* s) {
    int64_t now = fire_gpio_nowMicros() * 1000;
    int done[FIRE_GPIOB_SIM_LINES], in[FIRE_GPIOB_SIM_LINES], i, k;
    memset(done, 0, sizeof done);
    s->advancing = 1;
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) {
        int64_t at = now;
        uint32_t longest = 0;
        if (done[i] || s->line[i].pwm == NULL || !s->line[i].pwm->running) continue;
        fire_gpiob_simNet(s, i, in);
        if (fire_gpiob_simWatched(s, in)) {
            for (k = 0; k < FIRE_GPIOB_SIM_LINES; k++) {
                const FireGpioPwm* p = in[k] ? s->line[k].pwm : NULL;
                if (p == NULL || !p->running) continue;
                if (p->period > longest) longest = p->period;
                if (p->fresh && p->newPeriod > longest) longest = p->newPeriod;
            }
            at = now - (int64_t)longest * FIRE_GPIOB_EVENT_QUEUE;
        }
        for (k = 0; k < FIRE_GPIOB_SIM_LINES; k++) {
            if (!in[k] || s->line[k].pwm == NULL) continue;
            done[k] = 1;
            fire_gpiob_simJump(s->line[k].pwm, at);
            s->line[k].out = s->line[k].pwm->level;
        }
        for (;;) {
            FireGpioPwm* p = NULL;
            int64_t due;
            int lv = fire_gpiob_simLevelOf(s, in);
            for (k = 0; k < FIRE_GPIOB_SIM_LINES; k++) if (in[k]) fire_gpiob_simBecomes(&s->line[k], lv, at / 1000);
            for (k = 0; k < FIRE_GPIOB_SIM_LINES; k++)
                if (in[k] && s->line[k].pwm != NULL && s->line[k].pwm->running && (p == NULL || s->line[k].pwm->due < p->due)) p = s->line[k].pwm;
            if (p == NULL || p->due > now) break;
            due = p->due;
            for (k = 0; k < FIRE_GPIOB_SIM_LINES; k++) {   /* (edges of the same time are one change) */
                FireGpioPwm* q = in[k] ? s->line[k].pwm : NULL;
                if (q == NULL || !q->running || q->due != due) continue;
                fire_gpio_pwmEdge(q, due);
                s->line[k].out = q->level;
            }
            at = due;
        }
    }
    s->advancing = 0;
}

/* The frequency of a chip (0: it has none of its own). */
static double fire_gpiob_pwmChipHz(const char* chip) {
    const FireGpioPwmChip* c;
    for (c = g_gpioPwm->chips; c != NULL; c = c->next) if (strcmp(c->name, chip) == 0) return c->hz;
    return 0;
}
/* ... the one that counts for the lines of the chip, and for a pin. */
static double fire_gpiob_pwmChipInForce(const char* chip) {
    double hz = fire_gpiob_pwmChipHz(chip);
    return hz > 0 ? hz : g_gpioPwm->hz;
}
static double fire_gpiob_pwmHz(const FireGpioPin* p) { return p->pwm->hz > 0 ? p->pwm->hz : fire_gpiob_pwmChipInForce(p->chip); }

/* Gives a pin its frequency and duty: from its next period on, from a constant level at once. */
static void fire_gpiob_pwmApply(FireGpioPin* p) {
    if (!p->isSim) { fire_gpio_pwmSet(p->line, p->pwm->inForce, p->pwm->duty); return; }
    {
        FireGpioSim* s = g_gpioSim;
        uint32_t period = fire_gpio_pwmPeriod(FIRE_GPIOB_PWM_TICKS, p->pwm->inForce);
        const FireGpioPwm* other = NULL;
        int i;
        fire_gpiob_simAdvance(s);
        for (i = 0; i < FIRE_GPIOB_SIM_LINES && other == NULL; i++)
            if (s->line[i].pwm != NULL && s->line[i].pwm->running && s->line[i].pwm != &p->pwm->sim && s->line[i].pwm->period == period) other = s->line[i].pwm;
        fire_gpio_pwmPut(&p->pwm->sim, period, fire_gpio_pwmHigh(period, p->pwm->duty), other, fire_gpio_nowMicros() * 1000);
        s->line[p->simLine].out = p->pwm->sim.level;
        fire_gpiob_simSettle(s);
        fire_gpiob_simAdvance(s);   /* (a period that begins at once) */
        fire_gpiob_simTell(p->simLine);
    }
}
static void fire_gpiob_pwmWrite(FireGpioPin* p, double duty) {
    if (duty == p->pwm->duty) return;
    p->pwm->duty = duty;
    fire_gpiob_pwmApply(p);
}
static void fire_gpiob_pwmStop(FireGpioPin* p) {
    if (p->isSim) {
        FireGpioSim* s = g_gpioSim;
        fire_gpiob_simAdvance(s);
        s->line[p->simLine].pwm = NULL;
        s->line[p->simLine].out = 0;
        fire_gpiob_simSettle(s);
    } else fire_gpio_pwmStop(p->line);
    free(p->pwm);
    p->pwm = NULL;
}
/* The program has ended (its pins are given back already): the frequencies are the ones of the start again. */
static void fire_gpiob_pwmForget(FireGpioPwmProgram* program) {
    while (program->chips != NULL) { FireGpioPwmChip* c = program->chips; program->chips = c->next; free(c); }
    free(program);
    g_gpioPwm = NULL;
}
static const FireGpioPin* fire_gpiob_simPwmOf(int line);
static void fire_gpiob_pwmReport(char* text, size_t size) {
    FireGpioSim* s = g_gpioSim;
    unsigned long levels = 0;
    size_t n;
    int i, any = 0;
    fire_gpiob_simAdvance(s);
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) {
        const FireGpioPin* p = fire_gpiob_simPwmOf(i);
        if (p != NULL) any = 1;
        if (p != NULL ? p->pwm->duty > 0 : s->line[i].level != 0) levels |= 1UL << i;
    }
    if (!any) return;
    n = (size_t)snprintf(text, size, "#%lu", levels);
    for (i = 0; i < FIRE_GPIOB_SIM_LINES; i++) {
        const FireGpioPin* p = fire_gpiob_simPwmOf(i);
        int tenths;
        if (p == NULL) continue;
        tenths = (int)(p->pwm->duty * 1000 + 0.5);
        n += (size_t)(tenths % 10 == 0 ? snprintf(text + n, size - n, " %d=%d%%", i, tenths / 10) : snprintf(text + n, size - n, " %d=%d.%d%%", i, tenths / 10, tenths % 10));
    }
}
/* false: out of memory (the error is set). */
static int fire_gpiob_pwmProgram(void) {
    if (g_gpioPwm != NULL) return 1;
    g_gpioPwm = (FireGpioPwmProgram*)calloc(1, sizeof(FireGpioPwmProgram));
    if (g_gpioPwm == NULL) { fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory."); return 0; }
    g_gpioPwm->hz = FIRE_GPIOB_PWM_START;
    g_gpioPwm->advance = fire_gpiob_simAdvance;
    g_gpioPwm->write = fire_gpiob_pwmWrite;
    g_gpioPwm->stop = fire_gpiob_pwmStop;
    g_gpioPwm->report = fire_gpiob_pwmReport;
    g_gpioPwm->forget = fire_gpiob_pwmForget;
    return 1;
}

/* A frequency as the program gives it (undefined: 0). 0: it is outside 1 Hz to `max` (the text is set). */
static int fire_gpiob_pwmRange(double hz, double max, const char* where) {
    if (hz >= 1 && hz <= max) return 1;
    fire_gpiob_failf(FIRE_GPIO_E_INVALID_ARGUMENT, "The PWM frequency%s is 1 to %d Hz, not %g.", where, (int)max, hz);
    return 0;
}
static int fire_gpiob_pwmFits(const FireGpioPin* p, double hz) {
    double max = p->isSim ? FIRE_GPIOB_PWM_MAX : fire_gpio_pwmMax();
    char where[64];
    if (hz >= 1 && hz <= max) return 1;
    snprintf(where, sizeof where, " of line %d of %.24s", p->number, p->chip);
    return fire_gpiob_pwmRange(hz, max, where);
}
static double fire_gpiob_real(Value v) { return v.kind == K_Undefined ? 0 : v.kind == K_Float ? (double)v.f : (double)v.i; }
/* What the pins that depend on a frequency run with after one was set: 0 - a line cannot do it, nothing is changed (the caller takes its setting back). */
static int fire_gpiob_pwmFollow(void) {
    size_t i;
    for (i = 1; i < g_gpioPinCount; i++) {
        FireGpioPin* p = g_gpioPins[i];
        if (p != NULL && p->pwm != NULL && !fire_gpiob_pwmFits(p, fire_gpiob_pwmHz(p))) return 0;
    }
    for (i = 1; i < g_gpioPinCount; i++) {
        FireGpioPin* p = g_gpioPins[i];
        double hz;
        if (p == NULL || p->pwm == NULL) continue;
        hz = fire_gpiob_pwmHz(p);
        if (hz == p->pwm->inForce) continue;
        p->pwm->inForce = hz;
        fire_gpiob_pwmApply(p);
    }
    return 1;
}
static FireGpioPin* fire_gpiob_findPwm(Value h) {
    FireGpioPin* p = fire_gpiob_find(h);
    if (p != NULL && p->pwm == NULL) { fire_gpiob_fail(FIRE_GPIO_E_INVALID_ARGUMENT, "The pin has no PWM (call Pwm first)."); return NULL; }
    return p;
}

/* (the results of the functions that take a frequency: 1 done, 0 an error, -1 the frequency is outside the range - an ArgumentException) */

/* Makes the pin an output with PWM that starts at 0; frequency: undefined - the one of the chip or the program. */
static Value fire_gpio_PwmStart(Value h, Value frequency) {
    FireGpioPin* p = fire_gpiob_find(h);
    FireGpioPinPwm* w;
    double hz = fire_gpiob_real(frequency);
    int own = frequency.kind != K_Undefined;
    if (p == NULL || !fire_gpiob_pwmProgram()) return Int(0);
    if (!p->isSim && fire_gpio_pwmMax() <= 0) {   /* (the platform says why) */
        FireGpioStatus st;
        fire_gpio_pwmStart(p->line, hz, &st);
        fire_gpiob_failStatus(&st);
        return Int(0);
    }
    if (!fire_gpiob_pwmFits(p, own ? hz : fire_gpiob_pwmChipInForce(p->chip))) return Int(-1);
    if (!fire_gpio_Configure(h, Int(1), Int(0), Int(0), Int(0)).i) return Int(0);   /* (an output that is low; PWM it had ends) */
    w = (FireGpioPinPwm*)calloc(1, sizeof(FireGpioPinPwm));
    if (w == NULL) { fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory."); return Int(0); }
    w->hz = own ? hz : 0;
    w->inForce = own ? hz : fire_gpiob_pwmChipInForce(p->chip);
    if (p->isSim) {
        w->sim.period = fire_gpio_pwmPeriod(FIRE_GPIOB_PWM_TICKS, w->inForce);
        w->sim.phase = fire_gpio_pwmNextPhase(&g_gpioPwm->simPhase);
        g_gpioSim->line[p->simLine].pwm = &w->sim;
    } else {
        FireGpioStatus st;
        if (!fire_gpio_pwmStart(p->line, w->inForce, &st)) { free(w); fire_gpiob_failStatus(&st); return Int(0); }
    }
    p->pwm = w;
    if (p->isSim) fire_gpiob_simTell(p->simLine);
    fire_gpiob_ok();
    return Int(1);
}
/* The duty, 0 to 1 (what is outside is cut). */
static Value fire_gpio_PwmSetDuty(Value h, Value duty) {
    FireGpioPin* p = fire_gpiob_findPwm(h);
    double d = fire_gpiob_real(duty);
    if (p == NULL) return Bool(false);
    fire_gpiob_pwmWrite(p, d > 0 ? (d < 1 ? d : 1) : 0);
    fire_gpiob_ok();
    return Bool(true);
}
static Value fire_gpio_PwmDuty(Value h) {
    FireGpioPin* p = fire_gpiob_findPwm(h);
    if (p == NULL) return Undef();
    fire_gpiob_ok();
    return Float((Real)p->pwm->duty);
}
/* The frequency of a pin; undefined: it has none of its own any more. */
static Value fire_gpio_PwmSetPinFrequency(Value h, Value frequency) {
    FireGpioPin* p = fire_gpiob_findPwm(h);
    double before;
    if (p == NULL) return Int(0);
    if (frequency.kind != K_Undefined && !fire_gpiob_pwmFits(p, fire_gpiob_real(frequency))) return Int(-1);
    before = p->pwm->hz;
    p->pwm->hz = fire_gpiob_real(frequency);
    if (!fire_gpiob_pwmFollow()) { p->pwm->hz = before; return Int(-1); }
    fire_gpiob_ok();
    return Int(1);
}
static Value fire_gpio_PwmPinFrequency(Value h) {
    FireGpioPin* p = fire_gpiob_findPwm(h);
    if (p == NULL) return Undef();
    fire_gpiob_ok();
    return Float((Real)p->pwm->inForce);
}
/* The frequency of a chip, "": of the program; undefined takes it back. */
static Value fire_gpio_PwmSetFrequency(Value chip, Value frequency) {
    double hz = fire_gpiob_real(frequency), before;
    double* at = NULL;
    char* name;
    if (!fire_gpiob_pwmProgram()) return Int(0);
    if (frequency.kind != K_Undefined && !fire_gpiob_pwmRange(hz, FIRE_GPIOB_PWM_MAX, "")) return Int(-1);
    name = fire_gpiob_utf8(chip);
    if (name == NULL) { fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory."); return Int(0); }
    if (name[0] == 0) { at = &g_gpioPwm->hz; if (hz == 0) hz = FIRE_GPIOB_PWM_START; }
    else {
        FireGpioPwmChip* c;
        for (c = g_gpioPwm->chips; c != NULL && at == NULL; c = c->next) if (strcmp(c->name, name) == 0) at = &c->hz;
        if (at == NULL) {
            c = (FireGpioPwmChip*)calloc(1, sizeof(FireGpioPwmChip) + strlen(name));
            if (c == NULL) { free(name); fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory."); return Int(0); }
            strcpy(c->name, name);
            c->next = g_gpioPwm->chips;
            g_gpioPwm->chips = c;
            at = &c->hz;
        }
    }
    free(name);
    before = *at;
    *at = hz;
    if (!fire_gpiob_pwmFollow()) { *at = before; return Int(-1); }
    fire_gpiob_ok();
    return Int(1);
}
static Value fire_gpio_PwmFrequency(Value chip) {
    char* name;
    double hz;
    if (!fire_gpiob_pwmProgram()) return Undef();
    name = fire_gpiob_utf8(chip);
    if (name == NULL) { fire_gpiob_fail(FIRE_GPIO_E_OTHER, "Out of memory."); return Undef(); }
    hz = fire_gpiob_pwmChipInForce(name);
    free(name);
    fire_gpiob_ok();
    return Float((Real)hz);
}

/* The PWM pin a line of the simulated chip hangs on: itself, else the first line it is wired to that has PWM (NULL: none). */
static const FireGpioPin* fire_gpiob_simPwmOf(int line) {
    int in[FIRE_GPIOB_SIM_LINES], k, at = -1;
    size_t i;
    if (g_gpioPwm == NULL || g_gpioSim == NULL) return NULL;
    if (g_gpioSim->line[line].pwm != NULL) at = line;
    else {
        fire_gpiob_simNet(g_gpioSim, line, in);
        for (k = 0; k < FIRE_GPIOB_SIM_LINES && at < 0; k++) if (in[k] && g_gpioSim->line[k].pwm != NULL) at = k;
    }
    for (i = 1; at >= 0 && i < g_gpioPinCount; i++)
        if (g_gpioPins[i] != NULL && g_gpioPins[i]->pwm != NULL && g_gpioPins[i]->isSim && g_gpioPins[i]->simLine == at) return g_gpioPins[i];
    return NULL;
}
#if defined(FIRE_LIBRARY) || defined(FIRE_SIM_HOST)
static void fire_gpiob_linkPwm(int line, double* hz, double* duty) {
    const FireGpioPin* p = fire_gpiob_simPwmOf(line);
    if (p != NULL) { *hz = p->pwm->inForce; *duty = p->pwm->duty; }
}
#endif
/* The duty and the frequency the program set for a line of the simulated chip, also through a wire; undefined: there is no PWM on it. */
static Value fire_gpio_SimDuty(Value line) {
    const FireGpioPin* p;
    if (!fire_gpiob_simLine(line.i)) return Undef();
    fire_gpiob_ok();
    p = fire_gpiob_simPwmOf((int)line.i);
    return p == NULL ? Undef() : Float((Real)p->pwm->duty);
}
static Value fire_gpio_SimFrequency(Value line) {
    const FireGpioPin* p;
    if (!fire_gpiob_simLine(line.i)) return Undef();
    fire_gpiob_ok();
    p = fire_gpiob_simPwmOf((int)line.i);
    return p == NULL ? Undef() : Float((Real)p->pwm->inForce);
}
#endif
