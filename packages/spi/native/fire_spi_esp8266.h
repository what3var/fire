/* fire spi package: SPI part in C on the ESP8266: the SPI driver of the ESP8266_RTOS_SDK (driver/spi.h). The chip has one SPI controller for programs, HSPI, on
 * fixed pins (SCLK = GPIO 14, MOSI = GPIO 13, MISO = GPIO 12; the other controller is the flash's), so there is one device name, "spi-1" (HSPI_HOST of the
 * SDK); "spi-1.5" names the chip select pin (GPIO 5) of the device, without it FIRE_SPI1_CS (GPIO 15, the hardware pin of HSPI) is used - several devices on one
 * bus differ in the chip select. Differences to the ESP32 (fire_spi_esp32.h):
 *   - the chip select is a GPIO that this file drives itself (the hardware CS of the controller would be released after each 64 bytes: the controller moves
 *     at most 64 bytes per transaction - FIRE_SPI_PIECE - and a transfer of the language is one with the chip select held low in between);
 *   - the clock is 80 MHz divided by a whole number from 1 to 64: the speed is rounded to the next slower one that exists, and the slowest is 1.25 MHz (a lower
 *     speed asked for is that);
 *   - the bits come out in the order of the register: `lsbFirst` sets it for the bits, the bytes keep the order of memory.
 * The setup of a device (mode, speed, bit order) is put in the controller when the device transfers, so devices with different setups can share the bus.
 * (Compiled against the SDK, not tried on a board yet.) The interface is the one of fire_spi_c.h. */
#ifndef FIRE_SPI_ESP8266_H
#define FIRE_SPI_ESP8266_H

#include <driver/gpio.h>
#include <driver/spi.h>
#include <esp_err.h>

#include "fire_spi_c.h"

#ifndef FIRE_SPI1_CS
#define FIRE_SPI1_CS 15
#endif
#define FIRE_SPI_PIECE 64

struct FireSpiDevice {
    int cs;
    int mode;
    int speed;
    int lsb;
    int connected;
};

static int g_fireSpiUsers = 0;
static FireSpiDevice* g_fireSpiCurrent = NULL;   /* the device whose setup is in the controller */

static int fire_spi_supported(void) { return 1; }

static int fire_spi_devices(FireSpiList* names, FireSpiStatus* st) {
    fire_spi_listFree(names);
    fire_spi_listAdd(names, "spi-1");
    return fire_spi_success(st);
}

static void fire_spi_apply(FireSpiDevice* d) {
    spi_interface_t interface;
    spi_clk_div_t div;
    int n = (80000000 + d->speed - 1) / d->speed;
    memset(&interface, 0, sizeof interface);
    interface.cpol = (d->mode >> 1) & 1;
    interface.cpha = d->mode & 1;
    interface.bit_tx_order = d->lsb ? 1 : 0;
    interface.bit_rx_order = d->lsb ? 1 : 0;
    interface.mosi_en = 1;
    interface.miso_en = 1;
    interface.cs_en = 0;   /* (the chip select is a pin of this file) */
    spi_set_interface(HSPI_HOST, &interface);
    div = (spi_clk_div_t)(n < 1 ? 1 : n > 64 ? 64 : n);
    spi_set_clk_div(HSPI_HOST, &div);
    g_fireSpiCurrent = d;
}

static int fire_spi_csPin(int cs, int level) {
    if (level >= 0) return gpio_set_level((gpio_num_t)cs, (uint32_t)level) == ESP_OK;
    {
        gpio_config_t cfg;
        memset(&cfg, 0, sizeof cfg);
        cfg.pin_bit_mask = 1UL << cs;
        cfg.mode = GPIO_MODE_OUTPUT;
        cfg.pull_up_en = GPIO_PULLUP_DISABLE;
        cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
        cfg.intr_type = GPIO_INTR_DISABLE;
        gpio_set_level((gpio_num_t)cs, 1);
        return gpio_config(&cfg) == ESP_OK;
    }
}

static FireSpiDevice* fire_spi_openDevice(const char* name, int mode, int speedHz, int lsbFirst, FireSpiStatus* st) {
    /* "spi-1" or "spi-1.5" */
    size_t n = strlen(name), i;
    int valid = n >= 5 && strncmp(name, "spi-", 4) == 0 && name[4] == '1';
    int cs = FIRE_SPI1_CS;
    FireSpiDevice* d;
    if (valid && n > 5) {
        valid = name[5] == '.' && n > 6 && n < 9;
        for (i = 6; valid && i < n; i++) if (name[i] < '0' || name[i] > '9') valid = 0;
        if (valid) cs = atoi(name + 6);
    }
    if (!valid) {
        fire_spi_fail(st, FIRE_SPI_E_NOT_FOUND, "There is no SPI device '%s' (the ESP8266 has \"spi-1\" (HSPI); \"spi-1.5\" names the chip select pin).", name);
        return NULL;
    }
    if (!GPIO_IS_VALID_GPIO(cs) || (cs >= 6 && cs <= 11) || cs == 12 || cs == 13 || cs == 14) {
        fire_spi_fail(st, FIRE_SPI_E_INVALID_ARGUMENT, "GPIO %d cannot be the chip select (6 to 11 are the flash's, 12 to 14 are the pins of the bus).", cs);
        return NULL;
    }
    if (g_fireSpiUsers == 0) {
        spi_config_t cfg;
        esp_err_t err;
        memset(&cfg, 0, sizeof cfg);
        cfg.interface.mosi_en = 1;
        cfg.interface.miso_en = 1;
        cfg.mode = SPI_MASTER_MODE;
        cfg.clk_div = SPI_10MHz_DIV;
        err = spi_init(HSPI_HOST, &cfg);
        if (err != ESP_OK) { fire_spi_fail(st, FIRE_SPI_E_BUSY, "The SPI bus %s is already in use or the driver does not start (%s).", name, esp_err_to_name(err)); return NULL; }
    }
    d = (FireSpiDevice*)calloc(1, sizeof(FireSpiDevice));
    if (d == NULL) {
        if (g_fireSpiUsers == 0) spi_deinit(HSPI_HOST);
        fire_spi_fail(st, FIRE_SPI_E_OTHER, "Out of memory.");
        return NULL;
    }
    d->cs = cs;
    d->mode = mode;
    d->speed = speedHz > 0 ? speedHz : 1000000;
    d->lsb = lsbFirst;
    fire_spi_csPin(cs, -1);
    g_fireSpiUsers++;
    fire_spi_success(st);
    return d;
}

static int fire_spi_configure(FireSpiDevice* d, int mode, int speedHz, int lsbFirst, FireSpiStatus* st) {
    if (speedHz < 1 || speedHz > 80000000) return fire_spi_fail(st, FIRE_SPI_E_INVALID_ARGUMENT, "The speed must be between 1 Hz and 80 MHz.");
    d->mode = mode;
    d->speed = speedHz;
    d->lsb = lsbFirst;
    if (g_fireSpiCurrent == d) g_fireSpiCurrent = NULL;   /* (put in the controller at the next transfer) */
    return fire_spi_success(st);
}

static int fire_spi_transfer(FireSpiDevice* d, const uint8_t* out, uint8_t* in, int n, FireSpiStatus* st) {
    int done;
    int ok = 1;
    uint32_t buffer[FIRE_SPI_PIECE / 4];   /* (words: the driver is fast with them) */
    if (g_fireSpiCurrent != d) fire_spi_apply(d);
    fire_spi_csPin(d->cs, 0);
    for (done = 0; done < n && ok; done += FIRE_SPI_PIECE) {
        int piece = n - done < FIRE_SPI_PIECE ? n - done : FIRE_SPI_PIECE;
        spi_trans_t t;
        memset(buffer, 0, sizeof buffer);
        if (out) memcpy(buffer, out + done, (size_t)piece);
        memset(&t, 0, sizeof t);
        t.mosi = buffer;
        t.miso = buffer;
        t.bits.mosi = (uint32_t)piece * 8;
        t.bits.miso = (uint32_t)piece * 8;
        if (spi_trans(HSPI_HOST, &t) != ESP_OK) ok = 0;
        else if (in) memcpy(in + done, buffer, (size_t)piece);
    }
    fire_spi_csPin(d->cs, 1);
    return ok ? fire_spi_success(st) : fire_spi_fail(st, FIRE_SPI_E_OTHER, "SPI transfer failed.");
}

static void fire_spi_closeDevice(FireSpiDevice* d) {
    if (!d) return;
    if (g_fireSpiCurrent == d) g_fireSpiCurrent = NULL;
    free(d);
    if (--g_fireSpiUsers == 0) spi_deinit(HSPI_HOST);
}

#endif
