/* fire gpio package: GPIO part in C on the ESP8266: the GPIO driver of the ESP8266_RTOS_SDK (driver/gpio.h). The chip is called "gpio" and its lines are the
 * GPIO numbers of the chip (D1 mini / NodeMCU: D0 = 16, D1 = 5, D2 = 4, D3 = 0, D4 = 2, D5 = 14, D6 = 12, D7 = 13, D8 = 15). Differences to the ESP32 (fire_gpio_esp32.h):
 *   - GPIO 6 to 11 belong to the flash and are refused; GPIO 1 and 3 are the console (usable when the program does not print);
 *   - GPIO 16 (the RTC pin, "D0") has no interrupt and no pull-up, only a pull-down; every other pin has a pull-up and no pull-down (asked for, an error);
 *   - an output has no open drain here; reading an output gives its level (the input register shows the pin);
 *   - the interrupt handler is in IRAM and notes the cycle counter, not a clock call in the flash: pollEdge turns it into microseconds - an edge that is
 *     polled more than 53 s (at 80 MHz) after it happened has a wrong time.
 * Edges are caught by an interrupt handler that notes the level in a small queue per pin; `fire_gpio_pollEdge` takes the next one (the fire code is never
 * called from the interrupt). (Outputs have worked on a board; inputs and edges are not tried yet.) The interface is the one of fire_gpio_c.h. */
#ifndef FIRE_GPIO_ESP8266_H
#define FIRE_GPIO_ESP8266_H

#include <driver/gpio.h>
#include <driver/soc.h>
#include <esp_attr.h>
#include <esp_clk.h>
#include <esp_err.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

#include "fire_gpio_c.h"

#define FIRE_GPIO_QUEUE 16

/* The software PWM (its state is made with the first PWM line, below): NULL while there is none. */
struct FireGpioPwmState;
static struct FireGpioPwmState* g_gpioPwmState = NULL;

struct FireGpioLine {
    int number;
    int direction;
    int handler;
    struct FireGpioPwm* pwm;   /* a PWM line (NULL: none) */
    int keepLow;               /* it was one: closed it stays an output that is low - a heater or a motor must not hang on a floating pin */
    /* written by the interrupt handler (the only producer), read by pollEdge (the only consumer) */
    volatile uint8_t events[FIRE_GPIO_QUEUE];
    volatile uint32_t cycles[FIRE_GPIO_QUEUE];   /* the cycle counter when the edge came */
    volatile uint32_t head;   /* the next slot to write */
    volatile uint32_t tail;   /* the next slot to read */
};

static int fire_gpio_supported(void) { return 1; }

static int64_t fire_gpio_nowMicros(void) { return (int64_t)esp_timer_get_time(); }
static int fire_gpio_flashPin(int n) { return n >= 6 && n <= 11; }

static int fire_gpio_chips(FireGpioList* names, FireGpioStatus* st) {
    fire_gpio_listFree(names);
    fire_gpio_listAdd(names, "gpio");
    return fire_gpio_success(st);
}

static FireGpioLine* fire_gpio_openLine(const char* chip, int line, FireGpioStatus* st) {
    FireGpioLine* l;
    if (strcmp(chip, "gpio") != 0) { fire_gpio_fail(st, FIRE_GPIO_E_NOT_FOUND, "There is no GPIO chip '%s' (the chip of the ESP8266 is \"gpio\").", chip); return NULL; }
    if (line < 0 || !GPIO_IS_VALID_GPIO(line)) { fire_gpio_fail(st, FIRE_GPIO_E_NOT_FOUND, "GPIO %d does not exist on this chip (the ESP8266 has GPIO 0 to 16).", line); return NULL; }
    if (fire_gpio_flashPin(line)) { fire_gpio_fail(st, FIRE_GPIO_E_NOT_FOUND, "GPIO %d is connected to the flash of the module and cannot be used.", line); return NULL; }
    l = (FireGpioLine*)calloc(1, sizeof(FireGpioLine));
    if (l == NULL) { fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "Out of memory."); return NULL; }
    l->number = line;
    fire_gpio_success(st);
    return l;
}

static void IRAM_ATTR fire_gpio_edgeHandler(void* arg) {
    FireGpioLine* l = (FireGpioLine*)arg;
    uint32_t next = (l->head + 1) % FIRE_GPIO_QUEUE;
    if (next == l->tail) return;   /* full: the newest edge is dropped */
    l->events[l->head] = gpio_get_level((gpio_num_t)l->number) ? 1 : 2;
    l->cycles[l->head] = soc_get_ccount();
    l->head = next;
}

/* gpio_set_level of the SDK reads the register it sets a bit in and writes it back: with the edges of the PWM in between (from an interrupt) that could undo one of
 * them. Without PWM it is the plain call. */
static void fire_gpio_setLevel(gpio_num_t pin, uint32_t level) {
    if (g_gpioPwmState == NULL) { gpio_set_level(pin, level); return; }
    portENTER_CRITICAL();
    gpio_set_level(pin, level);
    portEXIT_CRITICAL();
}

static int fire_gpio_configure(FireGpioLine* l, int direction, int pull, int edge, int value, FireGpioStatus* st) {
    gpio_num_t pin;
    gpio_config_t cfg;
    esp_err_t err;
    int drain = direction == 2;   /* (an output that only pulls low) */
    if (drain) direction = 1;
    if (direction < 0 || direction > 1 || pull < 0 || pull > 2 || edge < 0 || edge > 3) return fire_gpio_fail(st, FIRE_GPIO_E_INVALID_ARGUMENT, "Invalid pin setup.");
    if (direction == 1 && edge != 0) return fire_gpio_fail(st, FIRE_GPIO_E_INVALID_ARGUMENT, "Edges can only be watched on an input.");
    pin = (gpio_num_t)l->number;
    if (l->number == 16) {
        if (pull == 1) return fire_gpio_fail(st, FIRE_GPIO_E_INVALID_ARGUMENT, "GPIO 16 has no pull-up resistor (only a pull-down).");
        if (drain) return fire_gpio_fail(st, FIRE_GPIO_E_INVALID_ARGUMENT, "GPIO 16 has no open drain.");
        if (edge != 0) return fire_gpio_fail(st, FIRE_GPIO_E_INVALID_ARGUMENT, "GPIO 16 has no interrupt (it cannot watch edges).");
    } else if (pull == 2) return fire_gpio_fail(st, FIRE_GPIO_E_INVALID_ARGUMENT, "GPIO %d has no pull-down resistor (only GPIO 16 has one).", l->number);
    if (l->handler) { gpio_isr_handler_remove(pin); l->handler = 0; }
    memset(&cfg, 0, sizeof cfg);
    cfg.pin_bit_mask = 1UL << l->number;
    cfg.mode = drain ? GPIO_MODE_OUTPUT_OD : direction == 1 ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT;   /* (the input register shows an output pin as well: it can be read back) */
    cfg.pull_up_en = pull == 1 ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = pull == 2 ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
    cfg.intr_type = edge == 0 ? GPIO_INTR_DISABLE : edge == 1 ? GPIO_INTR_POSEDGE : edge == 2 ? GPIO_INTR_NEGEDGE : GPIO_INTR_ANYEDGE;
    if (direction == 1) fire_gpio_setLevel(pin, value ? 1 : 0);
    err = gpio_config(&cfg);
    if (err != ESP_OK) return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "gpio_config: %s", esp_err_to_name(err));
    if (direction == 1) fire_gpio_setLevel(pin, value ? 1 : 0);
    l->direction = direction;
    l->keepLow = 0;
    l->head = l->tail = 0;
    if (edge != 0) {
        static int installed = 0;
        if (!installed) {   /* (once for all pins: the SDK answers a second call with ESP_FAIL) */
            err = gpio_install_isr_service(0);
            if (err != ESP_OK && err != ESP_FAIL) return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "gpio_install_isr_service: %s", esp_err_to_name(err));
            installed = 1;
        }
        err = gpio_isr_handler_add(pin, fire_gpio_edgeHandler, l);
        if (err != ESP_OK) return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "gpio_isr_handler_add: %s", esp_err_to_name(err));
        l->handler = 1;
    }
    return fire_gpio_success(st);
}

static int fire_gpio_read(FireGpioLine* l, int* value, FireGpioStatus* st) {
    *value = gpio_get_level((gpio_num_t)l->number) ? 1 : 0;
    return fire_gpio_success(st);
}

static int fire_gpio_write(FireGpioLine* l, int value, FireGpioStatus* st) {
    if (l->direction != 1) return fire_gpio_fail(st, FIRE_GPIO_E_INVALID_ARGUMENT, "The pin is an input.");
    fire_gpio_setLevel((gpio_num_t)l->number, value ? 1 : 0);
    return fire_gpio_success(st);
}

static int fire_gpio_pollEdge(FireGpioLine* l, int* event, int64_t* micros, FireGpioStatus* st) {
    *event = 0;
    *micros = 0;
    if (l->tail == l->head) return fire_gpio_success(st);
    *event = l->events[l->tail];
    {   /* the cycles since the edge, as microseconds before now */
        uint32_t ago = soc_get_ccount() - l->cycles[l->tail];
        int mhz = esp_clk_cpu_freq() / 1000000;
        *micros = esp_timer_get_time() - (int64_t)(ago / (uint32_t)(mhz > 0 ? mhz : 80));
    }
    l->tail = (l->tail + 1) % FIRE_GPIO_QUEUE;
    return fire_gpio_success(st);
}

static void fire_gpio_closeLine(FireGpioLine* l) {
    if (!l) return;
    if (l->handler) gpio_isr_handler_remove((gpio_num_t)l->number);
    if (!l->keepLow) {   /* (no gpio_reset_pin in this SDK: the pin is an input without pull again) */
        gpio_config_t cfg;
        memset(&cfg, 0, sizeof cfg);
        cfg.pin_bit_mask = 1UL << l->number;
        cfg.mode = GPIO_MODE_INPUT;
        gpio_config(&cfg);
    }
    free(l);
}

/* ---- the software PWM ----
 * One hardware timer, FRC1, counts down to the next edge; its interrupt sets the lines (fire_gpio_pwm.h says which) and starts it for the edge after that. Is FRC1
 * free? In ESP8266_RTOS_SDK v3.4 only its own driver (components/esp8266/driver/hw_timer.c) touches it, and only the infrared transmitter (ir_tx.c) uses that:
 * the tick of FreeRTOS is the cycle counter's compare interrupt (port.c), esp_timer is made of FreeRTOS timers, the SDK's pwm.c uses the timer of the WiFi clock
 * (WDEV TSF0), and the closed libraries (libpp, libphy, libcore, libnet80211) do not contain its address, only that of FRC2. hw_timer_init says so when somebody has it.
 * The time is what FreeRTOS counts: the cycles up to the last tick (g_esp_os_cpu_clk) and the cycle counter, which the tick sets back to 0.
 * What the interrupt runs is in IRAM and its data in DRAM: hw_timer's own handler is, too. It needs no PWM library function and no other of the SDK - hw_timer_alarm_us
 * is in the flash, so the registers are written here. A program without PWM has none of this (its natives are not linked) but the pointer above.
 * (Compiled against the headers of the SDK, not tried on a board yet.) */
#include <driver/hw_timer.h>
#include <esp8266/eagle_soc.h>
#include <esp8266/gpio_struct.h>
#include <esp8266/timer_struct.h>

#define FIRE_GPIO_PWM_CODE IRAM_ATTR
#define FIRE_GPIO_PWM_LEVEL(p) fire_gpio_pwmLevel((uint32_t)((FireGpioLine*)(p)->line)->number, (p)->level)
static void IRAM_ATTR fire_gpio_pwmLevel(uint32_t pin, uint32_t level) {
    if (pin == 16) { if (level) SET_PERI_REG_MASK(RTC_GPIO_OUT, 0x1); else CLEAR_PERI_REG_MASK(RTC_GPIO_OUT, 0x1); }
    else if (level) GPIO.out_w1ts = 1UL << pin;
    else GPIO.out_w1tc = 1UL << pin;
}
#include "fire_gpio_pwm.h"

#define FIRE_GPIO_PWM_MAX 5000            /* Hz */
#define FIRE_GPIO_PWM_FRC1_ON 0x84        /* FRC1: on, 80 MHz / 16 = 5 MHz, once, edge interrupt */

typedef struct FireGpioPwmState {
    FireGpioPwmList list;
    int lines;
    uint32_t mhz;        /* cycles in a microsecond (80 or 160) */
    uint32_t shift;      /* cycles >> shift: ticks of FRC1 */
} FireGpioPwmState;

extern uint64_t g_esp_os_cpu_clk;   /* (port.c of FreeRTOS; its header declares it only for the run time statistics) */
/* (interrupts are off) */
static int64_t IRAM_ATTR fire_gpio_pwmClock(void) { return (int64_t)(g_esp_os_cpu_clk + soc_get_ccount()); }

/* Starts FRC1 for the next edge (off when there is none). */
static void IRAM_ATTR fire_gpio_pwmArm(FireGpioPwmState* s) {
    uint32_t ticks = 100;   /* the edges come faster than they can be made: 20 us for the rest of the program */
    frc1.ctrl.val = 0;
    if (s->list.first == NULL) return;
    {
        int64_t wait = s->list.first->due - fire_gpio_pwmClock();
        if (wait > 0) {
            ticks = (uint32_t)wait >> s->shift;   /* (at most two periods of 1 s: 32 bits are enough) */
            if (ticks < 10) ticks = 10;
            if (ticks > 0x7FFFFF) ticks = 0x7FFFFF;
        }
    }
    frc1.load.val = ticks;
    frc1.ctrl.val = FIRE_GPIO_PWM_FRC1_ON;
}
static void IRAM_ATTR fire_gpio_pwmTick(void* arg) {
    FireGpioPwmState* s = (FireGpioPwmState*)arg;
    int64_t begin = fire_gpio_pwmClock(), now = begin;
    uint32_t us = s->mhz, near = (us << 2) + us;   /* 5 us: an edge that near is waited for */
    uint32_t longest = near << 3;                  /* 40 us: the interrupt ends whatever is due */
    for (;;) {
        fire_gpio_pwmRun(&s->list, now);
        if (s->list.first == NULL) break;
        now = fire_gpio_pwmClock();
        if (s->list.first->due - now > (int64_t)near || now - begin > (int64_t)longest) break;
    }
    fire_gpio_pwmArm(s);
}

static double fire_gpio_pwmMax(void) { return FIRE_GPIO_PWM_MAX; }

static int fire_gpio_pwmStart(FireGpioLine* l, double hz, FireGpioStatus* st) {
    FireGpioPwm* p = (FireGpioPwm*)calloc(1, sizeof(FireGpioPwm));
    if (p == NULL) return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "Out of memory.");
    if (g_gpioPwmState == NULL) {
        FireGpioPwmState* s = (FireGpioPwmState*)calloc(1, sizeof(FireGpioPwmState));
        if (s == NULL) { free(p); return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "Out of memory."); }
        s->mhz = (uint32_t)(esp_clk_cpu_freq() / 1000000);
        s->shift = s->mhz > 80 ? 5 : 4;
        if (hw_timer_init(fire_gpio_pwmTick, s) != ESP_OK) {
            free(s);
            free(p);
            return fire_gpio_fail(st, FIRE_GPIO_E_BUSY, "The PWM needs the hardware timer FRC1, which is in use already.");
        }
        g_gpioPwmState = s;
    }
    p->line = l;
    p->phase = fire_gpio_pwmNextPhase(&g_gpioPwmState->list.phase);
    p->period = fire_gpio_pwmPeriod(g_gpioPwmState->mhz * 1000000.0, hz);
    g_gpioPwmState->lines++;
    l->pwm = p;
    l->keepLow = 1;
    return fire_gpio_success(st);
}

static void fire_gpio_pwmSet(FireGpioLine* l, double hz, double duty) {
    uint32_t period = fire_gpio_pwmPeriod(g_gpioPwmState->mhz * 1000000.0, hz), high = fire_gpio_pwmHigh(period, duty);
    const FireGpioPwm* first;
    portENTER_CRITICAL();
    first = g_gpioPwmState->list.first;
    fire_gpio_pwmListPut(&g_gpioPwmState->list, l->pwm, period, high, fire_gpio_pwmClock());
    if (g_gpioPwmState->list.first != first) fire_gpio_pwmArm(g_gpioPwmState);
    portEXIT_CRITICAL();
}

static void fire_gpio_pwmStop(FireGpioLine* l) {
    FireGpioPwmState* s = g_gpioPwmState;
    if (l->pwm == NULL) return;
    portENTER_CRITICAL();
    fire_gpio_pwmListRemove(&s->list, l->pwm);
    fire_gpio_pwmArm(s);
    portEXIT_CRITICAL();
    free(l->pwm);
    l->pwm = NULL;
    if (--s->lines == 0) {
        hw_timer_deinit();
        g_gpioPwmState = NULL;
        free(s);
    }
}

#endif
