# Old PCs: DOS, BIOS and Windows 3.x - and debugging them over a serial line

`-t dos16`, `-t dos32`, `-t bios16` (and `bios16-dos`) and `-t win16` build with Open Watcom (spark's setup wizard downloads it where it can - the page **Additional targets**, *Old systems*, also *Tools > Install Additional Targets...* - into `Toolchains/watcom` next to forge, or, where that
cannot be written, into the Toolchains folder of the user; `WATCOM` names a folder). This page is about
one thing they have in common: **debugging a program that runs on the old machine** (a real PC, DOSBox-X, QEMU) from spark over a **serial line (COM port)**.

The Open Watcom that forge and spark download is the portable archive of openwatcom.org. It builds `dos16`, `dos32` and `win16`; its C library cannot start
without DOS, so `bios16` and `bios16-dos` need the Open Watcom v2 of GitHub (`github.com/open-watcom/open-watcom-v2`, release `Current-build`,
`ow-snapshot.tar.xz`, about 160 MB): unpack it and set `WATCOM` to its folder. With the portable one the build stops and says so.

| Target | Machine | Debug transport | Status |
| --- | --- | --- | --- |
| `dos16` | DOS, 16 bit (huge model) | COM port, `FIRE_DEBUG_TRANSPORT_COM` | **tested** in DOSBox-X (`serial1=nullmodem`): breakpoint, step, variables, `evaluate`, input, output, end |
| `dos32` | DOS, 32 bit (DOS/32A) | COM port | **tested** in DOSBox-X |
| `bios16` | no DOS: the program is the boot image | COM1 (the console is on COM1 as well) | **tested** in QEMU (`-serial tcp:`) |
| `win16` | Windows 3.x | none | **not implemented** - see below |

Nothing here has run on a **real serial line or a real PC**: the 8250/16550 code (divisor, FIFO, interrupt, the ring buffer) follows the datasheet and runs correctly in the
emulators' UARTs (DOSBox-X's and QEMU's), but a real UART, a null-modem cable and an old BIOS may differ (a UART without FIFO - 8250/16450 - is covered by the code, not tried).

## The cases

```bash
forge conformance retro/dos16-debug retro/dos32-debug retro/bios16-debug     # needs Open Watcom, DOSBox-X (or QEMU), python3
```

Each builds `prog.fire` with `-m DEBUG --debug-info`, starts the emulator with COM1 connected to a TCP port and drives it with `tests/retro/tools/dbgclient.py` (a small
debugger client in Python: hello, breakpoints, scopes, `evaluate`, steps, the program's input line, the console output between the frames, the exit). The expected output
is in `prog.expected`. (The helper scripts `dosbox-serial.sh` and `qemu-bios-serial.sh` must not use DOSBox-X's `-silent`: it ends the emulator when the commands are done and
the last frames are lost.)

## How it works

The debug build contains the debug agent ([protocol](../spec/NATIVE_DEBUG_PROTOCOL.md), "COM-Port eines PCs"). A PC program has no threads for it: the agent **polls** the line
at the line hooks of the program and while it stands at a breakpoint. The line itself is read by the interrupt handler of the UART into a ring buffer. The agent drives the port
directly (no BIOS INT 14h, no Win16 comm API: INT 14h has no receive interrupt and no baud rates above 9600 on old BIOSes; the direct way is the most robust on DOS and does not
depend on the BIOS).

* **Port and baud rate** at build time: `-D FIRE_DEBUG_COM=2 -D FIRE_DEBUG_BAUD=9600` (default COM1, 115200 8N1); at run time in the DOS environment:
  `SET FIRE_DEBUG=COM2:9600;wait=60000`. `bios16` always uses COM1 at 115200.
  The wait (below) can be built in as well: `-D FIRE_DEBUG_WAIT_MS=60000` (`forge build -D NAME=VALUE` passes it on as a macro of the generated C; the environment wins).
* **Start the program on the PC, then connect the debugger**: the program prints `fire debug: waiting for the debugger on COM1 (115200 baud), 30 s` and waits up to 30 s (`wait=MS`;
  0 waits forever) for the first command. spark asks `hello` once a second until the program answers, so it does not matter which side starts first within that time.
  The wait is set in spark with the box **Wait** of the *Remote* strip (seconds; 0 = no limit; a PC 30 s by default, kept per target in `spark.remoteWaits`): *Start* builds it into the
  program (`-D FIRE_DEBUG_WAIT_MS=<ms>`), so it applies to the next *Start*, not to a program that is already on the PC. Nothing is passed while the default is chosen.
* **Output and input**: with the debugger connected the program's console output goes over the line **and** to the screen (`dos16`, `dos32`; the screen is the C library's
  `stdout`/`stderr`, so nothing of it reaches the line twice and the frames of the agent stay whole); what spark's input field sends is the program's standard input (it is
  not echoed on the screen). `bios16` writes to COM1 and the screen.
* **Limits**: one thread - a program with fire threads is not tested under the COM transport; `pause` and breakpoint changes while the program runs take effect at its next line
  (a program in `Sleep`, or in a long calculation without a line change, answers later); the port belongs to the agent - the program must not open it itself.
* `bios16` has a 64 KB data group: the agent takes its command buffer from the heap and its ring buffer is 512 bytes there (2 KB on DOS).
* **Long arrays**: with `#intwidth 16` an array, a buffer and a string have at most 32767 elements, on `dos16` too; a screen of 64000 bytes or a longer sound needs
  [`#arraywidth 32`](../language/07-arrays-and-lists.md#long-arrays-in-a-program-with-a-narrow-int). Without `#intwidth` an `int` has 64 bits there and nothing is needed.
* **Memory**: running out of memory is the catchable `OutOfMemoryException` on `dos32` (a reserve of 4 KB) and `dos16` (1 KB), in a program that catches it; `bios16` has no reserve
  (`"memoryReserve"` of the project sets it, `0`: none; at most 32000 bytes on the 16 bit targets - [Memory and stack](../language/14-exceptions.md#running-out-of-memory-or-stack)).

## In spark

Choose the target (the target box of the *Run* tool strip) - `esp32`, `esp8266`, `dos16`, `dos32`, `bios16`, `bios16-dos`: the *Remote* strip then shows the box **Interface** (the serial ports of this
machine), its baud rate, the wait and a refresh button, and **Start** (F5) debugs on the target. See [spark, "Debugging on a remote target"](../tools/spark.md). For a PC target *Start* builds the program
(`bin`-less: a temporary `.exe`, named in the Output panel); copy it to the PC, start it there, spark connects. spark has no upload for a PC (a serial transfer would need a
loader on the machine; a shared folder, a floppy image or the emulator's mounted folder do it).

## `win16` - not implemented

Windows 3.x programs have the agent hooks (`FIRE_DEBUG_AGENT` builds), but **no transport**: nothing talks to a debugger. The ways would be the Win16 comm API
(`OpenComm`, `ReadComm`, `WriteComm`; Windows owns the UART and its interrupt - the direct way of DOS is not allowed) polled from a timer or the message loop of the
program, or a TCP connection through a WinSock stack. Both need a message pump in the agent's wait loop (a program that stands at a breakpoint must still dispatch messages),
and neither could be tried: Wine does not give 16-bit programs a serial port, and no Windows 3.x machine or emulator with a serial line was available. It is better to say so
than to ship a guess; spark shows "cannot be debugged over an interface yet" for `win16`.
