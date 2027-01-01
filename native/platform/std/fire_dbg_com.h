/* fire native platform layer: the serial line of the debug agent on a PC (dos16, dos32 and bios16; docs/spec/NATIVE_DEBUG_PROTOCOL.md "Transport", "serial").
 * Open Watcom; included by fire_debug.h (FIRE_DEBUG_TRANSPORT_COM) in the program's translation unit only.
 *
 * The 8250/16550 UART directly, by port I/O: the BIOS (INT 14h) takes 9600 baud at most (115200 only with a FOSSIL driver) and has no receive buffer, a DOS
 * program that computes for a moment loses what the debugger sends. So the UART is programmed here (baud, 8N1, the FIFO) and what comes in is taken by the
 * interrupt of its line (IRQ 4 for COM1 and COM3, IRQ 3 for COM2 and COM4) into a ring buffer; the agent reads that ring (the program has no thread for it).
 * Sending waits for the transmitter (no flow control: the debugger's side is a PC that keeps up).
 *
 * Which port and speed: `FIRE_DEBUG_COM` (1..4, default 1) and `FIRE_DEBUG_BAUD` (default 115200) at build time (forge -D), or at run time the variable
 * `FIRE_DEBUG=COM2[:9600][;wait=MS]` of the DOS environment (bios16 has no environment: the build's values). The port's address is the one of the BIOS data area
 * (0040:0000); bios16 uses FIRE_BIOS_SERIAL (COM1 at 0x3F8: its console is on it too). The program must not use that port itself.
 *
 *   dbgComOpen(spec)   0: no such port
 *   dbgComRead(p, n)   what the interrupt collected (0: nothing now)
 *   dbgComWrite(p, n)  1: sent
 *   dbgComClose()      the vector and the mask back (also at the end of the program) */
#ifndef FIRE_DBG_COM_H
#define FIRE_DBG_COM_H

#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdlib.h>
#include <string.h>

#if defined(FIRE_TARGET_BIOS16) || defined(FIRE_TARGET_BIOS16_DOS)
#define DBG_COM_BIOS 1   /* (a program without DOS: its console is COM1, the vectors are the table itself) */
#endif
#ifndef FIRE_DEBUG_COM
#define FIRE_DEBUG_COM 1
#endif
#ifndef FIRE_DEBUG_BAUD
#define FIRE_DEBUG_BAUD 115200
#endif
#ifndef FIRE_DEBUG_COM_RING
#ifdef DBG_COM_BIOS
#define FIRE_DEBUG_COM_RING 512u    /* (DGROUP of bios16 is 64 KB with the program in it) */
#else
#define FIRE_DEBUG_COM_RING 2048u
#endif
/* bytes the interrupt keeps until the agent reads them (a power of two) */
#endif

#if defined(__386__)
#define DBG_COM_FAR
#define DBG_COM_LOW(seg, off) ((unsigned char*)(((unsigned long)(seg) << 4) + (unsigned long)(off)))
#else
#define DBG_COM_FAR __far
#define DBG_COM_LOW(seg, off) ((unsigned char __far*)MK_FP((seg), (off)))
#endif

static struct {
    unsigned base;
    int irq;
    int n;                           /* 0..3: COM1..COM4 */
    int open;
    int hooked;
    int masked;                      /* the line was masked in the PIC before (put back at the end) */
    volatile unsigned head, tail;    /* the interrupt writes at head, the agent reads at tail */
    volatile int overrun;
    unsigned long baud;
    unsigned char ring[FIRE_DEBUG_COM_RING];
} g_dbgCom;
typedef void (__interrupt __far *dbg_com_isr)(void);
static dbg_com_isr g_dbgComOld;

/* the interrupt: the UART's receive FIFO into the ring (the interrupt of a line may come from the UART of the other port of the same IRQ: it only looks at its own) */
static void __interrupt __far dbgComIsr(void) {
    while (inp(g_dbgCom.base + 5) & 1) {
        unsigned char b = (unsigned char)inp(g_dbgCom.base);
        unsigned next = (g_dbgCom.head + 1) & (FIRE_DEBUG_COM_RING - 1);
        if (next == g_dbgCom.tail) g_dbgCom.overrun = 1;
        else { g_dbgCom.ring[g_dbgCom.head] = b; g_dbgCom.head = next; }
    }
    (void)inp(g_dbgCom.base + 2);   /* (IIR: the interrupt is taken) */
    outp(0x20, 0x20);               /* (EOI to the first PIC: IRQ 3 and 4 are on it) */
}

#ifdef DBG_COM_BIOS
/* no DOS: the interrupt vector table directly (0000:0000, four bytes per vector) */
static dbg_com_isr dbgComGetVect(int n) { return *(dbg_com_isr DBG_COM_FAR*)DBG_COM_LOW(0, n * 4); }
static void dbgComSetVect(int n, dbg_com_isr isr) { *(dbg_com_isr DBG_COM_FAR*)DBG_COM_LOW(0, n * 4) = isr; }
#else
static dbg_com_isr dbgComGetVect(int n) { return _dos_getvect(n); }
static void dbgComSetVect(int n, dbg_com_isr isr) { _dos_setvect(n, isr); }
#endif

static void dbgComClose(void) {
    if (!g_dbgCom.open) return;
    outp(g_dbgCom.base + 1, 0);   /* no more interrupts from the UART */
    outp(g_dbgCom.base + 4, 0x03);   /* DTR, RTS; OUT2 off: its line no longer reaches the PIC */
    g_dbgCom.open = 0;
    if (g_dbgCom.hooked) {
        _disable();
        if (g_dbgCom.masked) outp(0x21, inp(0x21) | (1u << g_dbgCom.irq));
        dbgComSetVect(0x08 + g_dbgCom.irq, g_dbgComOld);
        g_dbgCom.hooked = 0;
        _enable();
    }
}

/* Opens the port: `spec` is `COMn[:baud]` (NULL, "": the build's defaults). 0 when the BIOS knows no such port. */
static int dbgComOpen(const char* spec) {
    int n = FIRE_DEBUG_COM - 1;
    unsigned long baud = FIRE_DEBUG_BAUD;
    unsigned base, divisor;
    if (spec && (spec[0] == 'C' || spec[0] == 'c') && (spec[1] == 'O' || spec[1] == 'o') && (spec[2] == 'M' || spec[2] == 'm') && spec[3] >= '1' && spec[3] <= '4') {
        n = spec[3] - '1';
        if (spec[4] == ':') { unsigned long b = (unsigned long)atol(spec + 5); if (b >= 50 && b <= 115200ul) baud = b; }
    }
#ifdef DBG_COM_BIOS
    base = n == 0 ? FIRE_BIOS_SERIAL : *(unsigned short DBG_COM_FAR*)DBG_COM_LOW(0x40, 2 * n);
#else
    base = *(unsigned short DBG_COM_FAR*)DBG_COM_LOW(0x40, 2 * n);   /* the BIOS data area: the ports it found */
#endif
    if (!base || g_dbgCom.open) return 0;
    g_dbgCom.base = base;
    g_dbgCom.n = n;
    g_dbgCom.irq = (n & 1) ? 3 : 4;
    g_dbgCom.head = g_dbgCom.tail = 0;
    g_dbgCom.overrun = 0;
    g_dbgCom.baud = baud;
    divisor = (unsigned)(115200ul / baud);
    if (divisor == 0) divisor = 1;
    outp(base + 1, 0);                  /* no interrupts while it is set up */
    outp(base + 3, 0x80);               /* DLAB: the divisor */
    outp(base + 0, (unsigned char)(divisor & 0xFF));
    outp(base + 1, (unsigned char)(divisor >> 8));
    outp(base + 3, 0x03);               /* 8N1 */
    outp(base + 2, 0xC7);               /* the FIFO on and empty, an interrupt at 14 bytes (the 8250 has none: it ignores this) */
    outp(base + 4, 0x0B);               /* DTR, RTS, OUT2 (the line to the PIC) */
    (void)inp(base); (void)inp(base + 5); (void)inp(base + 2); (void)inp(base + 6);
    g_dbgCom.open = 1;
    _disable();
    g_dbgComOld = dbgComGetVect(0x08 + g_dbgCom.irq);
    dbgComSetVect(0x08 + g_dbgCom.irq, dbgComIsr);
    g_dbgCom.masked = (inp(0x21) & (1u << g_dbgCom.irq)) != 0;
    outp(0x21, inp(0x21) & ~(1u << g_dbgCom.irq));
    g_dbgCom.hooked = 1;
    _enable();
    outp(base + 1, 0x01);               /* an interrupt when data came */
    atexit(dbgComClose);
    return 1;
}

static int dbgComRead(char* p, size_t n) {
    size_t got = 0;
    while (got < n && g_dbgCom.tail != g_dbgCom.head) {
        p[got++] = (char)g_dbgCom.ring[g_dbgCom.tail];
        g_dbgCom.tail = (g_dbgCom.tail + 1) & (FIRE_DEBUG_COM_RING - 1);
    }
    return (int)got;
}

/* Sends the bytes; waits for the transmitter register (the wait ends when nothing comes - no UART behind the port). */
static int dbgComWrite(const char* p, size_t n) {
    size_t i;
    if (!g_dbgCom.open) return 0;
    for (i = 0; i < n; i++) {
        unsigned long spin = 0;
        while (!(inp(g_dbgCom.base + 5) & 0x20)) if (++spin > 4000000ul) return 0;
        outp(g_dbgCom.base, (unsigned char)p[i]);
    }
    {   /* (the last byte leaves the shift register before the program goes on - it may end right after: the `exited` of the debugger) */
        unsigned long spin = 0;
        while (!(inp(g_dbgCom.base + 5) & 0x40)) if (++spin > 4000000ul) break;
    }
    return 1;
}

#endif
