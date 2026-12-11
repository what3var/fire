/* fire i2c package: I2C part in C on the ESP8266: the I2C master of the ESP8266_RTOS_SDK (driver/i2c.h). The chip has no I2C controller: the SDK clocks the
 * two pins in software, so there is one bus, "i2c-0", on any two GPIO pins - the default pins are SDA = GPIO 4 and SCL = GPIO 5 (D2 and D1 of a D1 mini and a
 * NodeMCU); set FIRE_I2C0_SDA / FIRE_I2C0_SCL in the target's defines to use others. Differences to the ESP32 (fire_i2c_esp32.h):
 *   - the speed is the SDK's (about 100 kHz at 80 MHz): `fire_i2c_setSpeed` checks the value and ignores it, like on Linux;
 *   - a transfer runs with the interrupts off (the SDK does this) - a long one disturbs WiFi, keep reads and writes short; it has no time limit, the
 *     device can only stretch the clock for FIRE_I2C_STRETCH_TICKS loops (a Timeout is not reported, the bus answers NoAck instead);
 *   - there is no probe command: an address is probed with an empty write (address byte and its ACK);
 *   - no internal pull-ups on the pins beyond the weak ones of the SDK (GPIO 16 cannot be used as SDA or SCL).
 * (Compiled against the SDK, not tried on a board yet.) The interface is the one of fire_i2c_c.h. */
#ifndef FIRE_I2C_ESP8266_H
#define FIRE_I2C_ESP8266_H

#include <driver/i2c.h>
#include <esp_err.h>

#include "fire_i2c_c.h"

#ifndef FIRE_I2C0_SDA
#define FIRE_I2C0_SDA 4
#endif
#ifndef FIRE_I2C0_SCL
#define FIRE_I2C0_SCL 5
#endif
#ifndef FIRE_I2C_STRETCH_TICKS
#define FIRE_I2C_STRETCH_TICKS 2000
#endif
#ifndef FIRE_I2C_TIMEOUT_MS
#define FIRE_I2C_TIMEOUT_MS 200
#endif

/* "0x48" */
static void fire_i2c_hex(char* text, size_t size, int address) { snprintf(text, size, "0x%02X", address & 0x7F); }

struct FireI2cBus { int speed; };
static int g_fireI2cOpen = 0;

static int fire_i2c_supported(void) { return 1; }

static int fire_i2c_buses(FireI2cList* names, FireI2cStatus* st) {
    fire_i2c_listFree(names);
    fire_i2c_listAdd(names, "i2c-0");
    return fire_i2c_success(st);
}

static FireI2cBus* fire_i2c_openBus(const char* name, int speedHz, FireI2cStatus* st) {
    i2c_config_t cfg;
    esp_err_t err;
    FireI2cBus* b;
    if (strcmp(name, "i2c-0") != 0) { fire_i2c_fail(st, FIRE_I2C_E_NOT_FOUND, "There is no I2C bus '%s' on this chip (the ESP8266 has \"i2c-0\", in software).", name); return NULL; }
    if (g_fireI2cOpen) { fire_i2c_fail(st, FIRE_I2C_E_BUSY, "The I2C bus %s is already in use.", name); return NULL; }
    memset(&cfg, 0, sizeof cfg);
    cfg.mode = I2C_MODE_MASTER;
    cfg.sda_io_num = (gpio_num_t)FIRE_I2C0_SDA;
    cfg.sda_pullup_en = GPIO_PULLUP_ENABLE;
    cfg.scl_io_num = (gpio_num_t)FIRE_I2C0_SCL;
    cfg.scl_pullup_en = GPIO_PULLUP_ENABLE;
    cfg.clk_stretch_tick = FIRE_I2C_STRETCH_TICKS;
    err = i2c_driver_install(I2C_NUM_0, I2C_MODE_MASTER);
    if (err != ESP_OK) { fire_i2c_fail(st, FIRE_I2C_E_OTHER, "i2c_driver_install: %s", esp_err_to_name(err)); return NULL; }
    err = i2c_param_config(I2C_NUM_0, &cfg);
    if (err != ESP_OK) { i2c_driver_delete(I2C_NUM_0); fire_i2c_fail(st, FIRE_I2C_E_OTHER, "i2c_param_config: %s", esp_err_to_name(err)); return NULL; }
    b = (FireI2cBus*)calloc(1, sizeof(FireI2cBus));
    if (b == NULL) { i2c_driver_delete(I2C_NUM_0); fire_i2c_fail(st, FIRE_I2C_E_OTHER, "Out of memory."); return NULL; }
    b->speed = speedHz > 0 ? speedHz : 100000;
    g_fireI2cOpen = 1;
    fire_i2c_success(st);
    return b;
}

static int fire_i2c_setSpeed(FireI2cBus* b, int speedHz, FireI2cStatus* st) {
    if (speedHz < 1000 || speedHz > 1000000) return fire_i2c_fail(st, FIRE_I2C_E_INVALID_ARGUMENT, "The speed must be between 1 kHz and 1 MHz.");
    b->speed = speedHz;   /* (the SDK's software clock has one speed) */
    return fire_i2c_success(st);
}

/* what a transfer that ended with an error means: the SDK says ESP_FAIL when a byte was not acknowledged */
static int fire_i2c_failEsp(FireI2cStatus* st, esp_err_t err, const char* what, int address) {
    char hex[8];
    fire_i2c_hex(hex, sizeof hex, address);
    if (err == ESP_FAIL || err == ESP_ERR_TIMEOUT) return fire_i2c_fail(st, FIRE_I2C_E_NO_ACK, "No device answered at address %s.", hex);
    if (err == ESP_ERR_INVALID_ARG) return fire_i2c_fail(st, FIRE_I2C_E_INVALID_ARGUMENT, "%s: invalid argument.", what);
    if (err == ESP_ERR_NO_MEM) return fire_i2c_fail(st, FIRE_I2C_E_OTHER, "%s: out of memory.", what);
    return fire_i2c_fail(st, FIRE_I2C_E_OTHER, "%s: %s", what, esp_err_to_name(err));
}

/* A transfer: start, address (write or read), the data, repeated start for the second part, stop. `out`/`in` may be empty. */
static int fire_i2c_transfer(int address, const uint8_t* out, int nout, uint8_t* in, int nin, int probeOnly, FireI2cStatus* st, const char* what) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    esp_err_t err;
    if (cmd == NULL) return fire_i2c_fail(st, FIRE_I2C_E_OTHER, "%s: out of memory.", what);
    err = i2c_master_start(cmd);
    if (err == ESP_OK && (nout > 0 || probeOnly)) {
        err = i2c_master_write_byte(cmd, (uint8_t)((address << 1) | I2C_MASTER_WRITE), true);
        if (err == ESP_OK && nout > 0) err = i2c_master_write(cmd, (uint8_t*)out, (size_t)nout, true);
    }
    if (err == ESP_OK && nin > 0) {
        if (nout > 0) err = i2c_master_start(cmd);   /* (the repeated start: no stop in between) */
        if (err == ESP_OK) err = i2c_master_write_byte(cmd, (uint8_t)((address << 1) | I2C_MASTER_READ), true);
        if (err == ESP_OK) err = i2c_master_read(cmd, in, (size_t)nin, I2C_MASTER_LAST_NACK);
    }
    if (err == ESP_OK) err = i2c_master_stop(cmd);
    if (err == ESP_OK) err = i2c_master_cmd_begin(I2C_NUM_0, cmd, pdMS_TO_TICKS(FIRE_I2C_TIMEOUT_MS));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK ? fire_i2c_success(st) : fire_i2c_failEsp(st, err, what, address);
}

static int fire_i2c_write(FireI2cBus* b, int address, const uint8_t* bytes, int n, FireI2cStatus* st) {
    (void)b;
    if (n <= 0) return fire_i2c_transfer(address, NULL, 0, NULL, 0, 1, st, "I2C write");
    return fire_i2c_transfer(address, bytes, n, NULL, 0, 0, st, "I2C write");
}

static int fire_i2c_read(FireI2cBus* b, int address, uint8_t* bytes, int n, FireI2cStatus* st) {
    (void)b;
    if (n <= 0) return fire_i2c_success(st);
    return fire_i2c_transfer(address, NULL, 0, bytes, n, 0, st, "I2C read");
}

static int fire_i2c_writeRead(FireI2cBus* b, int address, const uint8_t* out, int nout, uint8_t* in, int nin, FireI2cStatus* st) {
    (void)b;
    return fire_i2c_transfer(address, out, nout, in, nin, 0, st, "I2C transfer");
}

static int fire_i2c_probe(FireI2cBus* b, int address, int* present, FireI2cStatus* st) {
    FireI2cStatus probe;
    (void)b;
    *present = fire_i2c_transfer(address, NULL, 0, NULL, 0, 1, &probe, "I2C probe");
    return fire_i2c_success(st);   /* (a device that does not answer: not there) */
}

static void fire_i2c_closeBus(FireI2cBus* b) {
    if (!b) return;
    i2c_driver_delete(I2C_NUM_0);
    g_fireI2cOpen = 0;
    free(b);
}

#endif
