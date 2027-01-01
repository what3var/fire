/* fire gpio package: GPIO part in C on the ESP32: the GPIO driver of ESP-IDF (driver/gpio.h). The chip is called "gpio" and its lines are the GPIO
 * numbers of the chip. Edges are caught by an interrupt handler that notes the level in a small queue per pin; `fire_gpio_pollEdge` takes the next one (the fire
 * code is never called from the interrupt). (Not tried on a board yet.) The interface is the one of fire_gpio_c.h. */
#ifndef FIRE_GPIO_ESP32_H
#define FIRE_GPIO_ESP32_H

#include <driver/gpio.h>
#include <esp_err.h>
#include <esp_timer.h>

#include "fire_gpio_c.h"

#define FIRE_GPIO_QUEUE 16

struct FireGpioLine {
    int number;
    int direction;
    int handler;
    struct FireGpioPwm* pwm;   /* a PWM line (NULL: none) */
    int keepLow;               /* it was one: closed it stays an output that is low - a heater or a motor must not hang on a pin with a pull-up */
    /* written by the interrupt handler (the only producer), read by pollEdge (the only consumer) */
    volatile uint8_t events[FIRE_GPIO_QUEUE];
    volatile int64_t times[FIRE_GPIO_QUEUE];
    volatile uint32_t head;   /* the next slot to write */
    volatile uint32_t tail;   /* the next slot to read */
};

static int fire_gpio_supported(void) { return 1; }

static int64_t fire_gpio_nowMicros(void) { return (int64_t)esp_timer_get_time(); }

static int fire_gpio_chips(FireGpioList* names, FireGpioStatus* st) {
    fire_gpio_listFree(names);
    fire_gpio_listAdd(names, "gpio");
    return fire_gpio_success(st);
}

static FireGpioLine* fire_gpio_openLine(const char* chip, int line, FireGpioStatus* st) {
    FireGpioLine* l;
    if (strcmp(chip, "gpio") != 0) { fire_gpio_fail(st, FIRE_GPIO_E_NOT_FOUND, "There is no GPIO chip '%s' (the chip of the ESP32 is \"gpio\").", chip); return NULL; }
    if (line < 0 || !GPIO_IS_VALID_GPIO(line)) { fire_gpio_fail(st, FIRE_GPIO_E_NOT_FOUND, "GPIO %d does not exist on this chip.", line); return NULL; }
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
    l->times[l->head] = esp_timer_get_time();
    l->head = next;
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
    if (direction == 1 && !GPIO_IS_VALID_OUTPUT_GPIO(l->number)) return fire_gpio_fail(st, FIRE_GPIO_E_INVALID_ARGUMENT, "GPIO %d cannot be an output.", l->number);
    if (l->handler) { gpio_isr_handler_remove(pin); l->handler = 0; }
    memset(&cfg, 0, sizeof cfg);
    cfg.pin_bit_mask = 1ULL << l->number;
    cfg.mode = drain ? GPIO_MODE_INPUT_OUTPUT_OD : direction == 1 ? GPIO_MODE_INPUT_OUTPUT : GPIO_MODE_INPUT;   /* (an output can be read back) */
    cfg.pull_up_en = pull == 1 ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = pull == 2 ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
    cfg.intr_type = edge == 0 ? GPIO_INTR_DISABLE : edge == 1 ? GPIO_INTR_POSEDGE : edge == 2 ? GPIO_INTR_NEGEDGE : GPIO_INTR_ANYEDGE;
    if (direction == 1) gpio_set_level(pin, value ? 1 : 0);
    err = gpio_config(&cfg);
    if (err != ESP_OK) return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "gpio_config: %s", esp_err_to_name(err));
    if (direction == 1) gpio_set_level(pin, value ? 1 : 0);
    l->direction = direction;
    l->keepLow = 0;
    l->head = l->tail = 0;
    if (edge != 0) {
        err = gpio_install_isr_service(0);   /* once for all pins (an error that says "already installed" is fine) */
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "gpio_install_isr_service: %s", esp_err_to_name(err));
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
    gpio_set_level((gpio_num_t)l->number, value ? 1 : 0);
    return fire_gpio_success(st);
}

static int fire_gpio_pollEdge(FireGpioLine* l, int* event, int64_t* micros, FireGpioStatus* st) {
    *event = 0;
    *micros = 0;
    if (l->tail == l->head) return fire_gpio_success(st);
    *event = l->events[l->tail];
    *micros = l->times[l->tail];
    l->tail = (l->tail + 1) % FIRE_GPIO_QUEUE;
    return fire_gpio_success(st);
}

static void fire_gpio_closeLine(FireGpioLine* l) {
    if (!l) return;
    if (l->handler) gpio_isr_handler_remove((gpio_num_t)l->number);
    if (!l->keepLow) gpio_reset_pin((gpio_num_t)l->number);
    free(l);
}

/* ---- the software PWM ----
 * One general purpose timer (gptimer) of its own: it counts on, and its alarm is set to the next edge; the interrupt sets the lines (fire_gpio_pwm.h says which) and
 * the alarm for the edge after that. The package audio takes another gptimer and the timer 0 of LEDC, which is not used here: a chip with one gptimer only (ESP32-C2)
 * has either the PWM or that sound - the second one asked for says it is busy.
 * The interrupt's own code is in IRAM; it sets the pins through the registers (hal/gpio_ll.h, inline). It calls gptimer_get_raw_count and gptimer_set_alarm_action:
 * these are in IRAM with CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM. Without that option they are in the flash, which is right as long as the timer interrupt itself is held up
 * while the flash is written (the default: the edges come late then); with a timer interrupt that runs in that time it would crash, so there is no PWM then.
 * (Written against the headers of ESP-IDF 5 and 6, not tried on a board yet. It needs the component `esp_driver_gptimer`, in IDF 5.0 to 5.2 `driver`.) */
#if defined(__has_include)
#if __has_include(<driver/gptimer.h>) && __has_include(<hal/gpio_ll.h>)
#define FIRE_GPIO_PWM_GPTIMER 1
#endif
#endif
#if defined(FIRE_GPIO_PWM_GPTIMER) && (defined(CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM) || !(defined(CONFIG_GPTIMER_ISR_IRAM_SAFE) || defined(CONFIG_GPTIMER_ISR_CACHE_SAFE)))
#include <driver/gptimer.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <hal/gpio_ll.h>
#include <soc/gpio_struct.h>

#define FIRE_GPIO_PWM_CODE IRAM_ATTR
#define FIRE_GPIO_PWM_LEVEL(p) gpio_ll_set_level(&GPIO, (uint32_t)((FireGpioLine*)(p)->line)->number, (p)->level)
#include "fire_gpio_pwm.h"

#define FIRE_GPIO_PWM_MAX 5000          /* Hz */
#define FIRE_GPIO_PWM_TICKS 8000000     /* ticks in a second */
#define FIRE_GPIO_PWM_NEAR 40           /* 5 us: an edge that near is waited for */
#define FIRE_GPIO_PWM_LONGEST 320       /* 40 us: the interrupt ends whatever is due */
#define FIRE_GPIO_PWM_REST 160          /* ... and leaves the rest of the program 20 us */

typedef struct FireGpioPwmState {
    FireGpioPwmList list;
    int lines;
    gptimer_handle_t timer;
    gptimer_alarm_config_t alarm;
    portMUX_TYPE lock;      /* the list, against the interrupt (which may run on the other core) */
} FireGpioPwmState;
static FireGpioPwmState* g_gpioPwmState = NULL;   /* (made with the first PWM line) */

static int64_t IRAM_ATTR fire_gpio_pwmClock(FireGpioPwmState* s) {
    uint64_t count = 0;
    gptimer_get_raw_count(s->timer, &count);
    return (int64_t)count;
}
/* (the lock is held) Makes the edges that are due and sets the alarm for the next one. */
static void IRAM_ATTR fire_gpio_pwmServe(FireGpioPwmState* s) {
    int64_t begin = fire_gpio_pwmClock(s), now = begin, alarm;
    for (;;) {
        fire_gpio_pwmRun(&s->list, now);
        if (s->list.first == NULL) { gptimer_set_alarm_action(s->timer, NULL); return; }
        now = fire_gpio_pwmClock(s);
        alarm = s->list.first->due;
        if (now - begin > FIRE_GPIO_PWM_LONGEST) { if (alarm < now + FIRE_GPIO_PWM_REST) alarm = now + FIRE_GPIO_PWM_REST; }
        else if (alarm - now <= FIRE_GPIO_PWM_NEAR) continue;
        s->alarm.alarm_count = (uint64_t)alarm;
        gptimer_set_alarm_action(s->timer, &s->alarm);
        now = fire_gpio_pwmClock(s);
        if (alarm > now) return;   /* (an alarm that is over when it is set might not come) */
    }
}
static bool IRAM_ATTR fire_gpio_pwmTick(gptimer_handle_t timer, const gptimer_alarm_event_data_t* event, void* arg) {
    FireGpioPwmState* s = (FireGpioPwmState*)arg;
    (void)timer; (void)event;
    portENTER_CRITICAL_ISR(&s->lock);
    fire_gpio_pwmServe(s);
    portEXIT_CRITICAL_ISR(&s->lock);
    return false;
}

static double fire_gpio_pwmMax(void) { return FIRE_GPIO_PWM_MAX; }

static esp_err_t fire_gpio_pwmBegin(void) {
    gptimer_config_t config;
    gptimer_event_callbacks_t calls;
    portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    esp_err_t err;
    FireGpioPwmState* s = (FireGpioPwmState*)heap_caps_calloc(1, sizeof(FireGpioPwmState), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (s == NULL) return ESP_ERR_NO_MEM;
    s->lock = lock;
    memset(&config, 0, sizeof config);
    config.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    config.direction = GPTIMER_COUNT_UP;
    config.resolution_hz = FIRE_GPIO_PWM_TICKS;
    err = gptimer_new_timer(&config, &s->timer);
    if (err != ESP_OK) { free(s); return err; }
    memset(&calls, 0, sizeof calls);
    calls.on_alarm = fire_gpio_pwmTick;
    err = gptimer_register_event_callbacks(s->timer, &calls, s);
    if (err == ESP_OK) {
        err = gptimer_enable(s->timer);
        if (err == ESP_OK) {
            err = gptimer_start(s->timer);
            if (err != ESP_OK) gptimer_disable(s->timer);
        }
    }
    if (err != ESP_OK) { gptimer_del_timer(s->timer); free(s); return err; }
    g_gpioPwmState = s;
    return ESP_OK;
}

static int fire_gpio_pwmStart(FireGpioLine* l, double hz, FireGpioStatus* st) {
    FireGpioPwm* p = (FireGpioPwm*)heap_caps_calloc(1, sizeof(FireGpioPwm), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (p == NULL) return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "Out of memory.");
    if (g_gpioPwmState == NULL) {
        esp_err_t err = fire_gpio_pwmBegin();
        if (err != ESP_OK) {
            free(p);
            if (err == ESP_ERR_NOT_FOUND) return fire_gpio_fail(st, FIRE_GPIO_E_BUSY, "The PWM needs a gptimer of the chip: all of them are in use.");
            return fire_gpio_fail(st, FIRE_GPIO_E_OTHER, "gptimer: %s", esp_err_to_name(err));
        }
    }
    p->line = l;
    p->phase = fire_gpio_pwmNextPhase(&g_gpioPwmState->list.phase);
    p->period = fire_gpio_pwmPeriod(FIRE_GPIO_PWM_TICKS, hz);
    g_gpioPwmState->lines++;
    l->pwm = p;
    l->keepLow = 1;
    return fire_gpio_success(st);
}

static void fire_gpio_pwmSet(FireGpioLine* l, double hz, double duty) {
    FireGpioPwmState* s = g_gpioPwmState;
    uint32_t period = fire_gpio_pwmPeriod(FIRE_GPIO_PWM_TICKS, hz), high = fire_gpio_pwmHigh(period, duty);
    const FireGpioPwm* first;
    portENTER_CRITICAL(&s->lock);
    first = s->list.first;
    fire_gpio_pwmListPut(&s->list, l->pwm, period, high, fire_gpio_pwmClock(s));
    if (s->list.first != first) fire_gpio_pwmServe(s);
    portEXIT_CRITICAL(&s->lock);
}

static void fire_gpio_pwmStop(FireGpioLine* l) {
    FireGpioPwmState* s = g_gpioPwmState;
    if (l->pwm == NULL) return;
    portENTER_CRITICAL(&s->lock);
    fire_gpio_pwmListRemove(&s->list, l->pwm);
    fire_gpio_pwmServe(s);
    portEXIT_CRITICAL(&s->lock);
    free(l->pwm);
    l->pwm = NULL;
    if (--s->lines == 0) {
        gptimer_stop(s->timer);
        gptimer_disable(s->timer);
        gptimer_del_timer(s->timer);
        g_gpioPwmState = NULL;
        free(s);
    }
}
#else
#include "fire_gpio_pwm.h"
static double fire_gpio_pwmMax(void) { return 0; }
static int fire_gpio_pwmStart(FireGpioLine* l, double hz, FireGpioStatus* st) {
    (void)l; (void)hz;
#if defined(FIRE_GPIO_PWM_GPTIMER)
    return fire_gpio_fail(st, FIRE_GPIO_E_UNSUPPORTED, "The PWM needs CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM in this project (the timer interrupts run while the flash is written).");
#else
    return fire_gpio_fail(st, FIRE_GPIO_E_UNSUPPORTED, "The PWM needs the component esp_driver_gptimer in the project.");
#endif
}
static void fire_gpio_pwmSet(FireGpioLine* l, double hz, double duty) { (void)l; (void)hz; (void)duty; }
static void fire_gpio_pwmStop(FireGpioLine* l) { (void)l; }
#endif

#endif
