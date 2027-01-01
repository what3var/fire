#!/bin/sh
# Boots the floppy image of a bios16 program in QEMU (no display, at most 120 s) with COM1 connected to a TCP server on 127.0.0.1:<port> (a debugger,
# dbgclient.py); the debugger ends it. The program's end through isa-debug-exit ends QEMU as well.
#   qemu-bios-serial.sh <image> <port>
exec timeout 120 qemu-system-i386 -display none -serial "tcp:127.0.0.1:$2" -device isa-debug-exit,iobase=0xf4,iosize=1 \
    -drive "file=$1,format=raw,if=floppy" -boot a -no-reboot > "$1.qemu.log" 2>&1
