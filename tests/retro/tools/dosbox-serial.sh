#!/bin/sh
# Runs C:\PROG.EXE of a folder in DOSBox-X (no window, no sound) with COM1 connected to a TCP server on 127.0.0.1:<port> (a debugger, dbgclient.py) and stays
# until it is killed (the program's last bytes on the line need DOSBox-X to be there when the debugger reads them; the debugger ends it) - at most 120 s.
#   dosbox-serial.sh <folder> <port> [<arguments of PROG.EXE>]
dir=$1
port=$2
shift 2
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy exec timeout 120 dosbox-x -nogui -nomenu -set "cpu cycles=max" \
    -set "serial1=nullmodem server:127.0.0.1 port:$port transparent:1" \
    -c "mount c \"$dir\"" -c "c:" -c "PROG.EXE $*" > "$dir/dosbox.log" 2>&1
