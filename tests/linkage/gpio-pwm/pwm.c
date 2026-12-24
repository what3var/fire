/* The software PWM of the package gpio without hardware (docs/spec/GPIO_PWM.md): first the scheduler alone (fire_gpio_pwm.h) with a clock and lines of the test,
 * then the thread of Linux (fire_gpio_pwm_linux.h) with lines of the test, while pins are changed, stopped and freed, and the end of the process. Nothing here
 * depends on how fast the machine is: the thread's tests look at what has to hold whenever an edge comes. */
#define _GNU_SOURCE
#include <stdio.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "fire_gpio_c.h"

struct FireGpioPwmLine;
struct FireGpioLine { int number; int level; int open; int edges; struct FireGpioPwmLine* pwm; };
static void set(FireGpioLine* l, int level);
#define FIRE_GPIO_PWM_LINUX_SET(line, level) set((line), (level))
#include "fire_gpio_pwm_linux.h"

static int g_failed = 0;
#define CHECK(what) do { if (!(what)) { g_failed++; printf("line %d: %s\n", __LINE__, #what); } } while (0)

/* ---- the lines: what was set is written down (the scheduler's part), or only counted (the thread's) ---- */
static int64_t g_now = 0;
static char g_log[4096];
static int g_logging = 0;
static int* g_shared = NULL;   /* the levels as another process sees them */

static void set(FireGpioLine* l, int level) {
    CHECK(l->open);              /* a line that was given back is not touched */
    CHECK(l->level != level || !level);
    l->level = level;
    l->edges++;
    if (g_shared != NULL) g_shared[l->number] = level + 1;
    if (g_logging) { size_t n = strlen(g_log); snprintf(g_log + n, sizeof g_log - n, "%lld:%d%c ", (long long)g_now, l->number, level ? '+' : '-'); }
}

/* runs the scheduler up to `until` as a platform does: the time jumps to the next edge, `late` after it was due */
static void upTo(FireGpioPwmList* list, int64_t until, int64_t late) {
    while (list->first != NULL && list->first->due + late <= until) {
        g_now = list->first->due + late;
        fire_gpio_pwmRun(list, g_now);
    }
    g_now = until;
}
static void expect(const char* text, int line) {
    if (strcmp(g_log, text) != 0) { g_failed++; printf("line %d: %s\n    expected: %s\n", line, g_log, text); }
    g_log[0] = 0;
}
#define EXPECT(text) expect(text, __LINE__)

static void scheduler(void) {
    FireGpioPwmList list = { NULL, 0 };
    FireGpioLine line[3];
    FireGpioPwm p[3];
    int i;
    memset(line, 0, sizeof line);
    memset(p, 0, sizeof p);
    for (i = 0; i < 3; i++) { line[i].number = i; line[i].open = 1; p[i].line = &line[i]; }
    g_logging = 1;

    CHECK(fire_gpio_pwmPeriod(1e9, 200) == 5000000);
    CHECK(fire_gpio_pwmPeriod(1e9, 1) == 1000000000);
    CHECK(fire_gpio_pwmHigh(1000, 0) == 0 && fire_gpio_pwmHigh(1000, -1) == 0 && fire_gpio_pwmHigh(1000, 1) == 1000 && fire_gpio_pwmHigh(1000, 7) == 1000);
    CHECK(fire_gpio_pwmHigh(1000, 0.000001) == 1 && fire_gpio_pwmHigh(1000, 0.999999) == 999 && fire_gpio_pwmHigh(1000, 0.25) == 250);

    /* one pin: a quarter of the period */
    fire_gpio_pwmListPut(&list, &p[0], 1000, 250, 0);
    upTo(&list, 2999, 0);
    EXPECT("0:0+ 250:0- 1000:0+ 1250:0- 2000:0+ 2250:0- ");
    /* a new duty counts from the next period on, also when it comes in the middle of a pulse */
    upTo(&list, 3100, 0);
    fire_gpio_pwmListPut(&list, &p[0], 1000, 500, g_now);
    upTo(&list, 4999, 0);
    EXPECT("3000:0+ 3250:0- 4000:0+ 4500:0- ");
    /* ... a new frequency, too; of two values given within a period the last one counts */
    fire_gpio_pwmListPut(&list, &p[0], 400, 100, g_now);
    fire_gpio_pwmListPut(&list, &p[0], 500, 100, g_now);
    upTo(&list, 5999, 0);
    EXPECT("5000:0+ 5100:0- 5500:0+ 5600:0- ");
    /* 100 %: high from the next period on, and no edges any more: nothing is due */
    fire_gpio_pwmListPut(&list, &p[0], 500, 500, g_now);
    upTo(&list, 9000, 0);
    EXPECT("6000:0+ ");
    CHECK(list.first == NULL);
    /* from a constant level a new value counts at once: 0 %, then 10 % */
    fire_gpio_pwmListPut(&list, &p[0], 500, 0, g_now);
    CHECK(list.first == NULL);
    EXPECT("9000:0- ");
    fire_gpio_pwmListPut(&list, &p[0], 500, 0, g_now);
    EXPECT("");
    g_now = 9100;
    fire_gpio_pwmListPut(&list, &p[0], 500, 50, g_now);
    upTo(&list, 9700, 0);
    EXPECT("9100:0+ 9150:0- 9600:0+ 9650:0- ");
    /* 0 % from the next period on */
    fire_gpio_pwmListPut(&list, &p[0], 500, 0, g_now);
    upTo(&list, 12000, 0);
    EXPECT("");
    CHECK(list.first == NULL);

    /* pins of one frequency do not switch on together: their periods are shifted against each other; one of another frequency begins at once */
    p[1].phase = 32768;
    p[2].phase = 16384;
    fire_gpio_pwmListPut(&list, &p[0], 1000, 100, 12000);
    fire_gpio_pwmListPut(&list, &p[1], 1000, 100, 12000);
    fire_gpio_pwmListPut(&list, &p[2], 1000, 700, 12000);
    upTo(&list, 13999, 0);
    EXPECT("12000:0+ 12100:0- 12250:2+ 12500:1+ 12600:1- 12950:2- 13000:0+ 13100:0- 13250:2+ 13500:1+ 13600:1- 13950:2- ");
    /* a pin that is taken out is low and gets no edge; the others go on */
    upTo(&list, 14300, 0);
    g_log[0] = 0;
    fire_gpio_pwmListRemove(&list, &p[2]);
    fire_gpio_pwmListRemove(&list, &p[0]);
    upTo(&list, 14999, 0);
    EXPECT("14300:2- 14300:0- 14500:1+ 14600:1- ");
    fire_gpio_pwmListRemove(&list, &p[1]);
    CHECK(list.first == NULL);
    g_log[0] = 0;

    /* a clock that is always late: the edges are late, the period stays (it does not add up) */
    fire_gpio_pwmListPut(&list, &p[0], 1000, 400, 20000);
    upTo(&list, 23000, 30);
    EXPECT("20030:0+ 20430:0- 21030:0+ 21430:0- 22030:0+ 22430:0- ");
    /* late by more than the pulse: it keeps its length instead of vanishing */
    fire_gpio_pwmListRemove(&list, &p[0]);
    g_log[0] = 0;
    fire_gpio_pwmListPut(&list, &p[0], 1000, 50, 30000);
    g_now = 30300;
    fire_gpio_pwmRun(&list, g_now);
    CHECK(list.first != NULL && list.first->due == 30350);
    upTo(&list, 31500, 0);
    EXPECT("30300:0+ 30350:0- 31000:0+ 31050:0- ");
    /* late by many periods (the machine slept): it begins anew, nothing is made up for */
    g_now = 99000;
    fire_gpio_pwmRun(&list, g_now);
    upTo(&list, 100500, 0);
    EXPECT("99000:0+ 99050:0- 100000:0+ 100050:0- ");
    fire_gpio_pwmListRemove(&list, &p[0]);
    g_logging = 0;
}

/* ---- the thread ---- */
static FireGpioLine* lineNew(int number) {
    FireGpioLine* l = (FireGpioLine*)calloc(1, sizeof(FireGpioLine));
    l->number = number;
    l->open = 1;
    return l;
}
static void lineEnd(FireGpioLine* l) {
    fire_gpio_pwmStop(l);
    CHECK(l->level == 0);
    CHECK(l->pwm == NULL);
    l->open = 0;
    free(l);   /* (a thread that still touched it: the sanitizers see it) */
}
/* waits until the line had `n` more edges (as long as it takes) */
static void edges(FireGpioLine* l, int n) {
    int64_t end = 0;
    for (;;) {
        int have;
        fire_gpio_pwmLock();
        have = l->edges;
        fire_gpio_pwmUnlock();
        if (end == 0) end = have + n;
        if (have >= end) return;
        { struct timespec t = { 0, 1000000 }; nanosleep(&t, NULL); }
    }
}
static void thread(void) {
    FireGpioStatus st;
    FireGpioLine* l[6];
    unsigned seed = 7;
    int i, k;
    /* with a constant level the thread sleeps without an end; it is there while there is a line */
    l[0] = lineNew(0);
    CHECK(fire_gpio_pwmStart(l[0], 200, &st) && g_fireGpioPwm.running);
    fire_gpio_pwmSet(l[0], 200, 1);
    fire_gpio_pwmLock();
    CHECK(l[0]->level == 1 && l[0]->edges == 1 && g_fireGpioPwm.list.first == NULL);
    fire_gpio_pwmUnlock();
    /* edges come, and end with the line */
    fire_gpio_pwmSet(l[0], 1000, 0.5);
    edges(l[0], 10);
    lineEnd(l[0]);
    CHECK(!g_fireGpioPwm.running && g_fireGpioPwm.all == NULL);
    /* lines come and go and change while the thread runs */
    for (i = 0; i < 6; i++) { l[i] = lineNew(i); CHECK(fire_gpio_pwmStart(l[i], 1000, &st)); }
    for (k = 0; k < 3000; k++) {
        seed = seed * 1103515245 + 12345;
        i = (int)((seed >> 16) % 6);
        switch ((seed >> 24) % 8) {
        case 0: lineEnd(l[i]); l[i] = lineNew(i); CHECK(fire_gpio_pwmStart(l[i], 500, &st)); break;
        case 1: fire_gpio_pwmSet(l[i], 1000, 0); break;
        case 2: fire_gpio_pwmSet(l[i], 1000, 1); break;
        default: fire_gpio_pwmSet(l[i], 400 + (seed >> 20) % 600, ((seed >> 8) % 1000) / 1000.0); break;
        }
        if (k % 50 == 0) { struct timespec t = { 0, 1500000 }; nanosleep(&t, NULL); }
    }
    /* what was given last is what is in force */
    for (i = 0; i < 6; i++) fire_gpio_pwmSet(l[i], 1000, i / 5.0);
    edges(l[1], 8);
    fire_gpio_pwmLock();
    CHECK(!l[0]->pwm->pwm.running && l[0]->level == 0 && !l[5]->pwm->pwm.running && l[5]->level == 1);
    CHECK(l[1]->pwm->pwm.high == 200000 && l[1]->pwm->pwm.period == 1000000);
    fire_gpio_pwmUnlock();
    for (i = 0; i < 6; i++) lineEnd(l[i]);
    CHECK(!g_fireGpioPwm.running);
    /* a second program of the same process: it starts again */
    l[0] = lineNew(0);
    CHECK(fire_gpio_pwmStart(l[0], 1000, &st));
    fire_gpio_pwmSet(l[0], 1000, 0.3);
    edges(l[0], 4);
    lineEnd(l[0]);
}

/* ---- the end of the process ---- */
static void ownHandler(int sig) { (void)sig; _exit(5); }
static int child(int how, int* status) {
    pid_t pid;
    g_shared[1] = g_shared[2] = 0;
    fflush(stdout);
    pid = fork();
    if (pid == 0) {
        FireGpioStatus st;
        FireGpioLine* a = lineNew(1);
        FireGpioLine* b = lineNew(2);
        if (how < 0) signal(SIGTERM, ownHandler);
        if (!fire_gpio_pwmStart(a, 1000, &st) || !fire_gpio_pwmStart(b, 1000, &st)) _exit(9);
        fire_gpio_pwmSet(a, 1000, 1);      /* (a constant level has no edge that would come and end it) */
        fire_gpio_pwmSet(b, 1000, 0.5);
        edges(b, 3);
        if (how == 0) exit(3);
        if (how < 0) { fire_gpio_pwmStop(a); fire_gpio_pwmStop(b); }
        kill(getpid(), how < 0 ? SIGTERM : how);
        for (;;) pause();
    }
    return waitpid(pid, status, 0) == pid;
}
static void ending(void) {
    int status = 0;
    g_shared = (int*)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    /* (1: set low; 2 would be high) */
    CHECK(child(0, &status) && WIFEXITED(status) && WEXITSTATUS(status) == 3 && g_shared[1] == 1 && g_shared[2] == 1);
    CHECK(child(SIGTERM, &status) && WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM && g_shared[1] == 1 && g_shared[2] == 1);
    CHECK(child(SIGINT, &status) && WIFSIGNALED(status) && WTERMSIG(status) == SIGINT && g_shared[1] == 1 && g_shared[2] == 1);
    /* a handler of the program is left alone */
    CHECK(child(-1, &status) && WIFEXITED(status) && WEXITSTATUS(status) == 5);
}

int main(void) {
    scheduler();
    thread();
    ending();
    printf(g_failed ? "%d failed\n" : "ok\n", g_failed);
    return g_failed != 0;
}
