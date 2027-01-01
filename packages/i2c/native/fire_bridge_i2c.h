/* fire native bridge "i2c" (C): the natives behind `#import "i2c"` (docs/networking/README.md, "I2C"): the I2C bus as a controller - write to a device, read from it, write
 * then read with a repeated start, look which addresses answer. The fire side (I2c.Bus, I2c.Board, I2c.Sim - fire source) is the same in the VM and in a native
 * build; this file is what its `__I2c...` functions do.
 *
 * This file is the one implementation of the i2c natives, in C99 ("language": "c"): the native build puts it into the generated program, and the virtual machine
 * runs it in a shared library built from it (native/abi/fire_pkg_abi.h). The buses come with the package (fire_i2c_*; one file per platform, platformSources of i2c.fireproj, see
 * fire_i2c_c.h): /dev/i2c-N on a Linux board, the master driver of ESP-IDF on an ESP32. Where there is no hardware the list of buses is empty - but
 * one bus is always there:
 *
 *   "sim"   a simulated bus with devices that the program (or a test) puts on it: each device has a register file of 256 bytes that behaves like a typical sensor
 *           chip - the first byte written is the register number, more bytes are stored from there on (the number counts up), a read returns the bytes from the
 *           current register on (counting up). An address with no device does not answer (NoAck), as on a real bus. For tests, and to develop a program on a PC
 *           that later talks to the real device.
 *
 * A bus is an integer handle in a table of this bridge (handles are not used again). Every function reports an error the same way: a result of
 * -1/false/undefined and the code and message of this thread (`__I2cLastError`, `__I2cLastErrorMessage`, the slot of the io bridge), from which the fire code
 * throws a typed exception. A transfer is short (a few bytes at 100 kHz take a millisecond), so it is done in the call and not polled. */
#ifndef FIRE_BRIDGE_I2C_H
#define FIRE_BRIDGE_I2C_H

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fire_i2c_c.h"

/* (the codes are those of the platform layer: FIRE_I2C_E_*, the same numbers as I2c.I2cException.code) */

static int64_t fire_i2cb_fail(int code, const char* message) {
    g_ioError.code = code;
    snprintf(g_ioError.message, sizeof g_ioError.message, "%s", message);
    return -1;
}
static int64_t fire_i2cb_failf(int code, const char* format, ...) {
    char text[176];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return fire_i2cb_fail(code, text);
}
static void fire_i2cb_ok(void) { g_ioError.code = 0; g_ioError.message[0] = 0; }
static int64_t fire_i2cb_failStatus(const FireI2cStatus* s) { return fire_i2cb_fail(s->code, s->message); }

/* ---- text ---------------------------------------------------------------------------------------------------------------------------------- */
/* A fire string as UTF-8 (malloc; the caller frees it; NULL when out of memory); a lone surrogate becomes U+FFFD. */
static char* fire_i2cb_utf8(Value v) {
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
static Value fire_i2cb_str8(const char* text, OwnList* list) {
    size_t n = strlen(text), i;
    Str* s = allocStr((FireLen)n, list);
    for (i = 0; i < n; i++) strChars(s)[i] = (fire_char16)(uint8_t)text[i];
    return StrV(s);
}
/* "0x48" (the text has room for 16 bytes) */
static const char* fire_i2cb_hex(char* text, int64_t address) {
    snprintf(text, 16, "0x%02llX", (unsigned long long)(address & 0xFF));
    return text;
}

/* ---- the simulated bus ----------------------------------------------------------------------------------------------------------------------- */
enum { FIRE_I2CB_SIM_ADDRESSES = 128, FIRE_I2CB_SIM_REGISTERS = 256 };
typedef struct FireI2cSimDevice {
    int present;
    uint8_t regs[FIRE_I2CB_SIM_REGISTERS];
    int pointer;     /* the register the next byte is written to / read from */
    int port;        /* no registers: every byte written is the state of its outputs, and what is read (an expander as the PCF8574) */
    int written;     /* a port: how many bytes nobody has fetched yet (fire_i2cb_simWritePort), in a room of their own; 0x100: a transfer begins with it */
    int room;
    uint16_t* bytes;
} FireI2cSimDevice;
/* The devices on the simulated bus, one per address (NULL: nobody there). A device is made on the heap when it is put on the bus: the 33 KB of a bus with all
 * 128 addresses would be half the RAM of an ESP8266, and a program on a board pays for nothing it does not use. */
static FireI2cSimDevice* g_i2cSim[FIRE_I2CB_SIM_ADDRESSES];
static void fire_i2cb_simDrop(int64_t address) {
    if (g_i2cSim[address] != NULL) free(g_i2cSim[address]->bytes);
    free(g_i2cSim[address]);
    g_i2cSim[address] = NULL;
}
static void fire_i2cb_simClear(void) {
    int i;
    for (i = 0; i < FIRE_I2CB_SIM_ADDRESSES; i++) fire_i2cb_simDrop(i);
}

/* ---- the simulation of the editor: the link of a program that is debugged (native/abi/fire_sim_link.h). A converter of a circuit is a device on the simulated bus: the numbers of an
 * input go into its registers - with 8 bits register k for the channel k, with more bits 2k (the high byte) and 2k+1, as Circuits.I2cAdc has them -, and what the program writes into a
 * register is told, so that the output of the circuit follows. ---- */
#if defined(FIRE_LIBRARY) || defined(FIRE_SIM_HOST)
enum { FIRE_I2CB_PATIENCE = 3000 };      /* the most a program waits for the circuits at its beginning, in milliseconds, all together */
static int g_i2cLinked = -1;             /* -1: not asked yet */
static int g_i2cWaited;                  /* the milliseconds it has waited so far */
static int g_i2cAllTold;                 /* the circuits have said what is on the bus */
static uint8_t g_i2cFromSim[FIRE_I2CB_SIM_ADDRESSES];   /* 1: the device is one of a circuit; 2: it comes with its first number */
static const fire_host* fire_i2cb_linkHost(void) {
#ifdef FIRE_LIBRARY
    const fire_host* host = libraryHost();
#else
    const fire_host* host = fire_simHost();   /* (a native debug build: the runtime has the link) */
#endif
    if (g_i2cLinked < 0) g_i2cLinked = host != NULL && host->size >= (int32_t)(offsetof(fire_host, sim_take) + sizeof host->sim_take) && host->sim_take != NULL && host->sim_send(NULL, 0) != 0;
    return g_i2cLinked ? host : NULL;
}
static void fire_i2cb_linkReset(void) { g_i2cLinked = -1; g_i2cWaited = g_i2cAllTold = 0; memset(g_i2cFromSim, 0, sizeof g_i2cFromSim); }
static FireI2cSimDevice* fire_i2cb_simMake(int address) {
    FireI2cSimDevice* d = g_i2cSim[address];
    if (d == NULL) {
        d = (FireI2cSimDevice*)calloc(1, sizeof *d);
        if (d == NULL) return NULL;
        d->present = 1;
        g_i2cSim[address] = d;
        g_i2cFromSim[address] = 1;   /* (one the program made itself stays the program's) */
    }
    return d;
}
/* What the circuits have said since the last look. */
static void fire_i2cb_simNow(void) {
    const fire_host* host = fire_i2cb_linkHost();
    unsigned char r[FIRE_SIM_RECORD];
    if (host == NULL) return;
    while (host->sim_take(FIRE_SIM_I2C, r, (int32_t)sizeof r) == 1) {
        FireI2cSimDevice* d;
        if (r[0] == FIRE_SIM_THERE && r[2] == 255) { g_i2cAllTold = 1; continue; }
        if (r[2] >= FIRE_I2CB_SIM_ADDRESSES) continue;
        if (r[0] == FIRE_SIM_THERE) {
            if (r[3] == 0) {
                FireI2cSimDevice* made = fire_i2cb_simMake(r[2]);
                if (made != NULL && g_i2cFromSim[r[2]] == 1) made->port = r[4] == 1;
            }
            else if (r[3] == 1) { if (g_i2cSim[r[2]] == NULL) g_i2cFromSim[r[2]] = 2; }
            else if (g_i2cFromSim[r[2]]) {
                if (g_i2cFromSim[r[2]] == 1) fire_i2cb_simDrop(r[2]);
                g_i2cFromSim[r[2]] = 0;
            }
            continue;
        }
        if (r[0] != FIRE_SIM_VALUE || r[3] >= 128) continue;
        d = fire_i2cb_simMake(r[2]);
        if (d == NULL) return;
        if (r[4] <= 8) d->regs[r[3]] = r[16];
        else { d->regs[2 * r[3]] = r[17]; d->regs[2 * r[3] + 1] = r[16]; }
    }
}
/* The device at the address (NULL: nobody there). A program that has just begun waits for the circuits to say what is on the bus: without that its first access would find nobody. */
static FireI2cSimDevice* fire_i2cb_simFind(int64_t address) {
    fire_i2cb_simNow();
    while (g_i2cSim[address] == NULL && (!g_i2cAllTold || g_i2cFromSim[address] == 2) && g_i2cWaited < FIRE_I2CB_PATIENCE && fire_i2cb_linkHost() != NULL) {
        fire_plat_sleepMs(1);
        g_i2cWaited++;
        fire_i2cb_simNow();
    }
    return g_i2cSim[address];
}
/* The program reads: a converter of a circuit measures now, if there is lockstep (fire_host.sim_reach). */
static void fire_i2cb_simReach(int64_t address) {
    const fire_host* host = fire_i2cb_linkHost();
    if (host == NULL || g_i2cFromSim[address] != 1 || g_i2cSim[address] == NULL || g_i2cSim[address]->port) return;
    if (host->size < (int32_t)(offsetof(fire_host, sim_reach) + sizeof host->sim_reach) || host->sim_reach == NULL) return;
    if (host->sim_reach()) fire_i2cb_simNow();
}
/* The program wrote the register: the circuits hear it. (The number of an input is the circuit's own.) */
static void fire_i2cb_simTell(int64_t address, int reg, int value) {
    const fire_host* host = fire_i2cb_linkHost();
    unsigned char r[FIRE_SIM_RECORD];
    if (host == NULL) return;
    memset(r, 0, sizeof r);
    r[0] = FIRE_SIM_REGISTER; r[1] = FIRE_SIM_I2C; r[2] = (unsigned char)address; r[3] = (unsigned char)reg; r[4] = (unsigned char)value;
    host->sim_send(r, (int32_t)sizeof r);
}
/* ... or to a port: all bytes, in their order. There is no room for them: the program waits - a real bus is much slower. */
static void fire_i2cb_simTellPort(int64_t address, const uint8_t* bytes, int n) {
    const fire_host* host = fire_i2cb_linkHost();
    int at, k, tries;
    if (host == NULL) return;
    for (at = 0; at < n; at += 8) {
        unsigned char r[FIRE_SIM_RECORD];
        k = n - at < 8 ? n - at : 8;
        memset(r, 0, sizeof r);
        r[0] = FIRE_SIM_WRITTEN; r[1] = FIRE_SIM_I2C; r[2] = (unsigned char)address; r[3] = (unsigned char)k;
        r[4] = (unsigned char)((at == 0 ? FIRE_SIM_FIRST : 0) | (at + k == n ? FIRE_SIM_LAST : 0));
        memcpy(r + 16, bytes + at, (size_t)k);
        for (tries = 0; tries < 200 && host->sim_send(r, (int32_t)sizeof r) < 0; tries++) fire_plat_sleepMs(1);
    }
}
#else
static void fire_i2cb_linkReset(void) { }
static FireI2cSimDevice* fire_i2cb_simFind(int64_t address) { return g_i2cSim[address]; }
#define fire_i2cb_simReach(address) ((void)0)
#define fire_i2cb_simTell(address, reg, value) ((void)0)
#define fire_i2cb_simTellPort(address, bytes, n) ((void)0)
#endif

/* A write to a port. The bytes wait for who looks after them (the newest 4096: nobody may). */
enum { FIRE_I2CB_SIM_WRITTEN = 4096 };
static void fire_i2cb_simWritePort(int64_t address, FireI2cSimDevice* d, const uint8_t* bytes, int n) {
    int i, first = 0;
    if (n > 0) d->regs[0] = bytes[n - 1];
    fire_i2cb_simTellPort(address, bytes, n);
    if (n > FIRE_I2CB_SIM_WRITTEN) { first = n - FIRE_I2CB_SIM_WRITTEN; n = FIRE_I2CB_SIM_WRITTEN; }
    if (d->written + n > d->room && d->room < FIRE_I2CB_SIM_WRITTEN) {
        int room = d->written + n + 64 < FIRE_I2CB_SIM_WRITTEN ? 2 * (d->written + n) + 64 : FIRE_I2CB_SIM_WRITTEN;
        uint16_t* more;
        if (room > FIRE_I2CB_SIM_WRITTEN) room = FIRE_I2CB_SIM_WRITTEN;
        more = (uint16_t*)realloc(d->bytes, (size_t)room * sizeof *more);
        if (more != NULL) { d->bytes = more; d->room = room; }
    }
    if (n > d->room) return;
    if (d->written + n > d->room) {
        const int lost = d->written + n - d->room;
        memmove(d->bytes, d->bytes + lost, (size_t)(d->written - lost) * sizeof *d->bytes);
        d->written -= lost;
    }
    for (i = 0; i < n; i++) d->bytes[d->written + i] = (uint16_t)(bytes[first + i] | (first + i == 0 ? 0x100 : 0));
    d->written += n;
}
/* A write: the first byte selects the register, the others are stored from there on (an empty write only asks "is anybody there"). */
static void fire_i2cb_simWrite(int64_t address, FireI2cSimDevice* d, const uint8_t* bytes, int n) {
    int i;
    if (d->port) { fire_i2cb_simWritePort(address, d, bytes, n); return; }
    if (n == 0) return;
    d->pointer = bytes[0];
    for (i = 1; i < n; i++) {
        d->regs[d->pointer] = bytes[i];
        fire_i2cb_simTell(address, d->pointer, bytes[i]);
        d->pointer = (d->pointer + 1) % FIRE_I2CB_SIM_REGISTERS;
    }
}
static void fire_i2cb_simRead(FireI2cSimDevice* d, uint8_t* bytes, int n) {
    int i;
    if (d->port) { memset(bytes, d->regs[0], (size_t)n); return; }
    for (i = 0; i < n; i++) {
        bytes[i] = d->regs[d->pointer];
        d->pointer = (d->pointer + 1) % FIRE_I2CB_SIM_REGISTERS;
    }
}

/* ---- the buses ------------------------------------------------------------------------------------------------------------------------------- */
typedef struct FireI2cBusEntry {
    int isSim;
    FireI2cBus* bus;
    char* name;
} FireI2cBusEntry;

static void fire_i2cb_release(FireI2cBusEntry* b) {
    if (b == NULL) return;
    if (b->bus) fire_i2c_closeBus(b->bus);
    free(b->name);
    free(b);
}

/* The open buses; the handle is the index (0 is not used). */
static FireI2cBusEntry** g_i2cBuses = NULL;
static size_t g_i2cBusCount = 1, g_i2cBusCap = 0;

/* The program has ended (the library for the VM stays loaded for the next one): closes the buses and takes the devices off the simulated bus. */
static void fire_i2c_reset(void) {
    size_t i;
    for (i = 1; i < g_i2cBusCount; i++) {
        fire_i2cb_release(g_i2cBuses[i]);
        g_i2cBuses[i] = NULL;
    }
    fire_i2cb_simClear();
    fire_i2cb_linkReset();
}

/* Puts a bus into the table: the handle (-1: out of memory, the bus is released). */
static int64_t fire_i2cb_add(FireI2cBusEntry* b) {
    if (g_i2cBusCount >= g_i2cBusCap) {
        size_t cap = g_i2cBusCap ? g_i2cBusCap * 2 : 16;
        FireI2cBusEntry** grown = (FireI2cBusEntry**)realloc(g_i2cBuses, sizeof(FireI2cBusEntry*) * cap);
        if (grown == NULL) { fire_i2cb_release(b); return fire_i2cb_fail(FIRE_I2C_E_OTHER, "Out of memory."); }
        if (g_i2cBusCap == 0) grown[0] = NULL;
        g_i2cBuses = grown;
        g_i2cBusCap = cap;
    }
    g_i2cBuses[g_i2cBusCount] = b;
    return (int64_t)g_i2cBusCount++;
}
static FireI2cBusEntry* fire_i2cb_find(Value h) {
    int64_t i = h.i;
    if (i > 0 && (size_t)i < g_i2cBusCount && g_i2cBuses[i] != NULL) return g_i2cBuses[i];
    fire_i2cb_fail(FIRE_I2C_E_INVALID_HANDLE, "Invalid or already closed bus handle.");
    return NULL;
}
static int fire_i2cb_checkAddress(int64_t address) {
    if (address < 0 || address > 127) { fire_i2cb_failf(FIRE_I2C_E_INVALID_ARGUMENT, "Invalid address %lld (7 bits: 0..127).", (long long)address); return 0; }
    return 1;
}
static int fire_i2cb_checkRange(int64_t length, int64_t offset, int64_t count) {
    if (offset < 0 || count < 0 || offset > length || count > length - offset) {
        fire_i2cb_failf(FIRE_I2C_E_INVALID_ARGUMENT, "offset/count (%lld/%lld) are outside of the buffer (length %lld).", (long long)offset, (long long)count, (long long)length);
        return 0;
    }
    return 1;
}
static int fire_i2cb_checkCount(int64_t count) {
    if (count > 65535) { fire_i2cb_fail(FIRE_I2C_E_INVALID_ARGUMENT, "A transfer is at most 65535 bytes."); return 0; }
    return 1;
}
static int64_t fire_i2cb_noAck(int64_t address) {
    char hex[16];
    return fire_i2cb_failf(FIRE_I2C_E_NO_ACK, "No device answered at address %s.", fire_i2cb_hex(hex, address));
}

/* ---- natives --------------------------------------------------------------------------------------------------------------------------------- */
static Value fire_i2c_LastError(void) { return Int(g_ioError.code); }
static Value fire_i2c_LastErrorMessage(OwnList* list) { return fire_i2cb_str8(g_ioError.message, list); }
static Value fire_i2c_OpenCount(void) {
    int64_t n = 0;
    size_t i;
    for (i = 1; i < g_i2cBusCount; i++) if (g_i2cBuses[i] != NULL) n++;
    return Int(n);
}
/* 1 if this machine has I2C hardware (a driver for it and at least one bus; the simulated bus is there anyway), else 0. */
static Value fire_i2c_Supported(void) {
    FireI2cList hardware = { NULL, 0, 0 };
    FireI2cStatus st;
    int yes = 0;
    fire_i2cb_ok();
    if (fire_i2c_supported()) yes = fire_i2c_buses(&hardware, &st) && hardware.count > 0;
    fire_i2c_listFree(&hardware);
    return Int(yes ? 1 : 0);
}

/* The buses: "sim" first, then those of the hardware. */
static Value fire_i2c_Buses(OwnList* list) {
    FireI2cList hardware = { NULL, 0, 0 };
    FireI2cStatus st;
    Arr* a;
    size_t i;
    if (!fire_i2c_buses(&hardware, &st)) { fire_i2c_listFree(&hardware); fire_i2cb_failStatus(&st); return Undef(); }
    fire_i2cb_ok();
    a = allocArr((FireLen)(hardware.count + 1), list);
    arrItems(a)[0] = fire_i2cb_str8("sim", list);
    retain(arrItems(a)[0]);
    for (i = 0; i < hardware.count; i++) { arrItems(a)[i + 1] = fire_i2cb_str8(hardware.items[i], list); retain(arrItems(a)[i + 1]); }
    fire_i2c_listFree(&hardware);
    return ArrV(a);
}

static Value fire_i2c_Open(Value name, Value speed) {
    FireI2cBusEntry* b;
    int64_t handle;
    char* n = fire_i2cb_utf8(name);
    if (n == NULL) return Int(fire_i2cb_fail(FIRE_I2C_E_OTHER, "Out of memory."));
    if (speed.i < 1000 || speed.i > 5000000) { free(n); return Int(fire_i2cb_fail(FIRE_I2C_E_INVALID_ARGUMENT, "The speed must be between 1 kHz and 5 MHz.")); }
    b = (FireI2cBusEntry*)calloc(1, sizeof(FireI2cBusEntry));
    if (b == NULL) { free(n); return Int(fire_i2cb_fail(FIRE_I2C_E_OTHER, "Out of memory.")); }
    b->name = n;
    if (strcmp(n, "sim") == 0) b->isSim = 1;
    else {
        FireI2cStatus st;
        b->bus = fire_i2c_openBus(n, (int)speed.i, &st);
        if (b->bus == NULL) { fire_i2cb_release(b); return Int(fire_i2cb_failStatus(&st)); }
    }
    handle = fire_i2cb_add(b);
    if (handle < 0) return Int(-1);
    fire_i2cb_ok();
    return Int(handle);
}

/* Sets the clock speed in Hz (the simulated bus accepts any; Linux leaves it to the device tree). */
static Value fire_i2c_SetSpeed(Value h, Value speed) {
    FireI2cBusEntry* b = fire_i2cb_find(h);
    if (b == NULL) return Bool(false);
    if (speed.i < 1000 || speed.i > 5000000) { fire_i2cb_fail(FIRE_I2C_E_INVALID_ARGUMENT, "The speed must be between 1 kHz and 5 MHz."); return Bool(false); }
    if (!b->isSim) {
        FireI2cStatus st;
        if (!fire_i2c_setSpeed(b->bus, (int)speed.i, &st)) { fire_i2cb_failStatus(&st); return Bool(false); }
    }
    fire_i2cb_ok();
    return Bool(true);
}

/* Writes `count` bytes to the device; the number written, -1 on an error (NoAck: nobody answered). */
static Value fire_i2c_Write(Value h, Value address, Value buffer, Value offset, Value count) {
    FireI2cBusEntry* b;
    const uint8_t* bytes;
    FireBytes in;
    if (!bytesArg(buffer, "I2c.Device.Write", &in)) return Undef();
    if (!fire_i2cb_checkAddress(address.i) || !fire_i2cb_checkRange(in.length, offset.i, count.i) || !fire_i2cb_checkCount(count.i)) return Int(-1);
    b = fire_i2cb_find(h);
    if (b == NULL) return Int(-1);
    bytes = in.data + offset.i;
    if (b->isSim) {
        FireI2cSimDevice* d;
        d = fire_i2cb_simFind(address.i);
        if (d == NULL) return Int(fire_i2cb_noAck(address.i));
        fire_i2cb_simWrite(address.i, d, bytes, (int)count.i);
    } else {
        FireI2cStatus st;
        if (!fire_i2c_write(b->bus, (int)address.i, bytes, (int)count.i, &st)) return Int(fire_i2cb_failStatus(&st));
    }
    fire_i2cb_ok();
    return Int(count.i);
}

/* Reads `count` bytes from the device; the number read, -1 on an error. */
static Value fire_i2c_Read(Value h, Value address, Value buffer, Value offset, Value count) {
    FireI2cBusEntry* b;
    uint8_t* bytes;
    Buf* target = bufferArg(buffer, "I2c.Device.Read");
    if (target == NULL) return Undef();
    if (!fire_i2cb_checkAddress(address.i) || !fire_i2cb_checkRange(target->length, offset.i, count.i) || !fire_i2cb_checkCount(count.i)) return Int(-1);
    b = fire_i2cb_find(h);
    if (b == NULL) return Int(-1);
    bytes = target->data + offset.i;
    if (b->isSim) {
        FireI2cSimDevice* d;
        d = fire_i2cb_simFind(address.i);
        if (d == NULL) return Int(fire_i2cb_noAck(address.i));
        fire_i2cb_simReach(address.i);
        d = fire_i2cb_simFind(address.i);
        if (d == NULL) return Int(fire_i2cb_noAck(address.i));
        fire_i2cb_simRead(d, bytes, (int)count.i);
    } else {
        FireI2cStatus st;
        if (!fire_i2c_read(b->bus, (int)address.i, bytes, (int)count.i, &st)) return Int(fire_i2cb_failStatus(&st));
    }
    fire_i2cb_ok();
    return Int(count.i);
}

/* Writes, then reads with a repeated start in between (the usual way to read a register): the number read, -1 on an error. */
static Value fire_i2c_WriteRead(Value h, Value address, Value outBuffer, Value outOffset, Value outCount, Value inBuffer, Value inOffset, Value inCount) {
    FireI2cBusEntry* b;
    const uint8_t* out;
    uint8_t* in;
    FireBytes sent;
    Buf* target;
    if (!bytesArg(outBuffer, "I2c.Device.WriteRead", &sent)) return Undef();
    if ((target = bufferArg(inBuffer, "I2c.Device.WriteRead")) == NULL) return Undef();
    if (!fire_i2cb_checkAddress(address.i) || !fire_i2cb_checkRange(sent.length, outOffset.i, outCount.i) || !fire_i2cb_checkRange(target->length, inOffset.i, inCount.i)
        || !fire_i2cb_checkCount(outCount.i) || !fire_i2cb_checkCount(inCount.i)) return Int(-1);
    b = fire_i2cb_find(h);
    if (b == NULL) return Int(-1);
    out = sent.data + outOffset.i;
    in = target->data + inOffset.i;
    if (b->isSim) {
        FireI2cSimDevice* d;
        d = fire_i2cb_simFind(address.i);
        if (d == NULL) return Int(fire_i2cb_noAck(address.i));
        fire_i2cb_simWrite(address.i, d, out, (int)outCount.i);
        fire_i2cb_simReach(address.i);
        d = fire_i2cb_simFind(address.i);
        if (d == NULL) return Int(fire_i2cb_noAck(address.i));
        fire_i2cb_simRead(d, in, (int)inCount.i);
    } else {
        FireI2cStatus st;
        if (!fire_i2c_writeRead(b->bus, (int)address.i, out, (int)outCount.i, in, (int)inCount.i, &st)) return Int(fire_i2cb_failStatus(&st));
    }
    fire_i2cb_ok();
    return Int(inCount.i);
}

/* 1 if a device answers at the address, 0 if not; -1 on an error. */
static Value fire_i2c_Probe(Value h, Value address) {
    FireI2cBusEntry* b;
    int present = 0;
    if (!fire_i2cb_checkAddress(address.i)) return Int(-1);
    b = fire_i2cb_find(h);
    if (b == NULL) return Int(-1);
    if (b->isSim) present = fire_i2cb_simFind(address.i) != NULL;
    else {
        FireI2cStatus st;
        if (!fire_i2c_probe(b->bus, (int)address.i, &present, &st)) return Int(fire_i2cb_failStatus(&st));
    }
    fire_i2cb_ok();
    return Int(present ? 1 : 0);
}

static Value fire_i2c_Close(Value h) {
    int64_t i = h.i;
    if (i <= 0 || (size_t)i >= g_i2cBusCount || g_i2cBuses[i] == NULL) { fire_i2cb_fail(FIRE_I2C_E_INVALID_HANDLE, "Invalid or already closed bus handle."); return Bool(false); }
    fire_i2cb_release(g_i2cBuses[i]);
    g_i2cBuses[i] = NULL;
    fire_i2cb_ok();
    return Bool(true);
}

/* ---- the simulated bus from the outside ------------------------------------------------------------------------------------------------------ */
/* Puts a device on the simulated bus (its registers are all 0); an existing one is replaced. */
static Value fire_i2c_SimAdd(Value address, Value port) {
    if (!fire_i2cb_checkAddress(address.i)) return Bool(false);
    fire_i2cb_simDrop(address.i);
    g_i2cSim[address.i] = (FireI2cSimDevice*)calloc(1, sizeof(FireI2cSimDevice));
    if (g_i2cSim[address.i] == NULL) { fire_i2cb_fail(FIRE_I2C_E_OTHER, "Out of memory (the simulated device)."); return Bool(false); }
    g_i2cSim[address.i]->present = 1;
    g_i2cSim[address.i]->port = port.i != 0;
    fire_i2cb_ok();
    return Bool(true);
}
static Value fire_i2c_SimRemove(Value address) {
    if (!fire_i2cb_checkAddress(address.i)) return Bool(false);
    fire_i2cb_simDrop(address.i);
    fire_i2cb_ok();
    return Bool(true);
}
static FireI2cSimDevice* fire_i2cb_simDevice(Value address, Value reg) {
    FireI2cSimDevice* d;
    if (!fire_i2cb_checkAddress(address.i)) return NULL;
    if (reg.i < 0 || reg.i >= FIRE_I2CB_SIM_REGISTERS) { fire_i2cb_failf(FIRE_I2C_E_INVALID_ARGUMENT, "Invalid register %lld (0..255).", (long long)reg.i); return NULL; }
    d = fire_i2cb_simFind(address.i);
    if (d == NULL) {
        char hex[16];
        fire_i2cb_failf(FIRE_I2C_E_NO_ACK, "There is no simulated device at address %s.", fire_i2cb_hex(hex, address.i));
        return NULL;
    }
    return d;
}
/* Sets a register of a simulated device from the outside (a sensor value that changed). */
static Value fire_i2c_SimSetRegister(Value address, Value reg, Value value) {
    FireI2cSimDevice* d = fire_i2cb_simDevice(address, reg);
    if (d == NULL) return Bool(false);
    d->regs[reg.i] = (uint8_t)(value.i & 0xFF);
    fire_i2cb_ok();
    return Bool(true);
}
/* A register of a simulated device (what a program wrote there); -1 on an error. */
static Value fire_i2c_SimGetRegister(Value address, Value reg) {
    FireI2cSimDevice* d = fire_i2cb_simDevice(address, reg);
    if (d == NULL) return Int(-1);
    fire_i2cb_ok();
    return Int(d->regs[reg.i]);
}
/* The bytes written to a port (SimAdd) since the last call: how many of them `buffer` got, the oldest first; -1 on an error. `transfer`: those of the next transfer alone (one whose
 * beginning is lost, and what finds no room in the buffer, are left out). */
static Value fire_i2c_SimFetch(Value address, Value buffer, Value transfer) {
    Buf* target = bufferArg(buffer, "I2c.Sim.Fetch");
    FireI2cSimDevice* d;
    int n, i, from = 0;
    if (target == NULL) return Undef();
    d = fire_i2cb_simDevice(address, Int(0));
    if (d == NULL) return Int(-1);
    if (transfer.i) {
        while (from < d->written && !(d->bytes[from] & 0x100)) from++;
        n = from;
        while (n < d->written && (n == from || !(d->bytes[n] & 0x100))) n++;
    } else n = (size_t)d->written < (size_t)target->length ? d->written : (int)target->length;
    for (i = from; i < n && (size_t)(i - from) < (size_t)target->length; i++) target->data[i - from] = (uint8_t)d->bytes[i];
    if (n > 0) {
        d->written -= n;
        memmove(d->bytes, d->bytes + n, (size_t)d->written * sizeof *d->bytes);
    }
    fire_i2cb_ok();
    return Int(i - from);
}
/* Takes all devices off the simulated bus (open buses stay open). */
static Value fire_i2c_SimReset(void) {
    fire_i2cb_simClear();
    fire_i2cb_ok();
    return Bool(true);
}

#endif
