#!/usr/bin/env python3
"""A debugger for the cases of tests/retro/*-debug: it speaks the framed protocol of docs/spec/NATIVE_DEBUG_PROTOCOL.md over a TCP connection that the
emulator makes of the program's COM1 (DOSBox-X: serial1=nullmodem, QEMU: -serial tcp:), runs a small session and prints what it saw - the case compares that.

  dbgclient.py --port P [--break LINE]... [--steps N] [--eval EXPR]... [--input TEXT] [--screen FILE] -- <command that starts the emulator>

The client listens on 127.0.0.1:P, starts the command, asks `hello` every second until the program greets (the program was started before the line was there),
sets the breakpoints (of the program's first source), lets the program run, and at every stop prints `stopped <reason> line N` and the variables of the scope
(`scope name=value ...`) and the --eval values; after the first stop it steps --steps times (`step line`), then continues until the program ends. The console
lines of the program (what is no frame) are printed as `console: ...`. A garbled frame (wrong CRC) counts as `bad frames`.
--screen FILE: the file the program's standard output was redirected to in the emulator (DOS: `PROG.EXE > SCREEN.TXT`, the screen of a PC under the debugger shows what
the program writes as well as the line): its lines are printed as `screen: ...` and `screen frames N` counts the bytes of frames (RS, \\x1e) in it - 0: nothing of the
protocol got onto the screen."""
import argparse
import json
import socket
import subprocess
import sys
import time


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


class Line:
    def __init__(self, conn):
        self.conn = conn
        self.conn.settimeout(0.2)
        self.buf = b""
        self.frames = []
        self.console = []
        self.bad = 0
        self.next_id = 1

    def send(self, cmd, **fields):
        fields = dict(fields, id=self.next_id, cmd=cmd)
        self.next_id += 1
        js = json.dumps(fields, separators=(",", ":"))
        if TRACE:
            print(">>", js[:200], file=sys.stderr)
        self.conn.sendall(b"\x1eFD:" + js.encode() + b"*" + b"%04x" % crc16(js.encode()) + b"\n")
        return fields["id"]

    def pump(self):
        try:
            got = self.conn.recv(4096)
        except socket.timeout:
            got = None
        if got == b"":
            return False
        if got:
            self.buf += got
            if TRACE:
                print("raw", got[-120:], file=sys.stderr)
        while b"\n" in self.buf:
            line, self.buf = self.buf.split(b"\n", 1)
            line = line.rstrip(b"\r")
            rs = line.find(b"\x1e")
            if rs > 0:
                self.console.append(line[:rs].decode("utf-8", "replace"))
                line = line[rs:]
            if rs >= 0 and line.startswith(b"\x1eFD:"):
                body = line[4:]
                star = body.rfind(b"*")
                if star < 0 or crc16(body[:star]) != int(body[star + 1:] or b"0", 16):
                    self.bad += 1
                    continue
                self.frames.append(json.loads(body[:star]))
            elif line:
                self.console.append(line.decode("utf-8", "replace"))
        return True


TRACE = False


def main():
    global TRACE
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--break", dest="breaks", type=int, action="append", default=[])
    ap.add_argument("--steps", type=int, default=0)
    ap.add_argument("--eval", dest="evals", action="append", default=[])
    ap.add_argument("--input", default=None)
    ap.add_argument("--screen", default=None)
    ap.add_argument("--timeout", type=float, default=100)
    ap.add_argument("--trace", action="store_true", help="print every frame to stderr")
    ap.add_argument("emulator", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    TRACE = a.trace
    cmd = a.emulator[1:] if a.emulator[:1] == ["--"] else a.emulator
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", a.port))
    srv.listen(1)
    srv.settimeout(30)
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    out = []
    try:
        conn, _ = srv.accept()
    except socket.timeout:
        print("no connection from the emulator")
        proc.kill()
        return 1
    line = Line(conn)
    deadline = time.time() + a.timeout
    hello = None
    asked = 0
    seen = 0
    stops = 0
    steps_left = a.steps
    state = "hello"
    exited = None
    pending = {}
    while time.time() < deadline and exited is None:
        alive = line.pump()
        if not alive:
            break
        if state == "hello" and time.time() - asked >= 1.0:
            line.send("hello")
            asked = time.time()
        while seen < len(line.frames):
            f = line.frames[seen]
            seen += 1
            if a.trace:
                print("<<", json.dumps(f)[:200], file=sys.stderr)
            ev = f.get("event")
            if ev == "hello" and hello is None:
                hello = f
                out.append("hello transport=%s target=%s engine=%s" % (f["transport"], f["target"], f["engine"]))
                state = "connected"
                src = f["firstUserSource"]
                line.send("breakpoints", breakpoints=[[src, n] for n in a.breaks])
                line.send("continue", thread=f["mainThread"])
                if a.input:
                    conn.sendall(a.input.encode() + b"\n")   # (the program's standard input: a line that is no frame)
            elif ev == "stopped":
                if f["reason"] == "entry":
                    continue
                stops += 1
                out.append("stopped %s line %d" % (f["reason"], f["line"]))
                rid = line.send("scopes", thread=f["thread"])
                pending[rid] = ("scopes", f["thread"])
                for e in a.evals:
                    pending[line.send("evaluate", thread=f["thread"], expression=e)] = ("eval", e)
            elif ev == "exited":
                exited = f["code"]
            elif "re" in f and f["re"] in pending:
                kind, what = pending.pop(f["re"])
                if kind == "scopes":
                    vals = []
                    for sc in f.get("scopes", []):
                        for v in sc["variables"]:
                            vals.append("%s=%s" % (v["name"], v["display"]))
                    out.append("scope " + " ".join(vals))
                    if not pending:
                        if steps_left > 0:
                            steps_left -= 1
                            line.send("step", thread=what, kind="line")
                        else:
                            line.send("continue", thread=what)
                else:
                    out.append("eval %s = %s" % (what, f["value"]["display"] if f.get("ok") else "error: " + f.get("error", "?")))
                    if not pending:
                        if steps_left > 0:
                            steps_left -= 1
                            line.send("step", thread=hello["mainThread"], kind="line")
                        else:
                            line.send("continue", thread=hello["mainThread"])
    for c in line.console:
        if not c.startswith("fire debug:"):
            out.append("console: " + c)
    out.append("exited %s" % exited if exited is not None else "no exit seen")
    out.append("bad frames %d" % line.bad)
    print("\n".join(out))
    try:
        conn.close()
    except OSError:
        pass
    time.sleep(0.5)
    proc.kill()
    if a.screen:
        time.sleep(0.5)
        try:
            with open(a.screen, "rb") as fh:
                screen = fh.read()
        except OSError:
            screen = None
        if screen is None:
            print("no screen file")
        else:
            print("\n".join("screen: " + l.decode("utf-8", "replace") for l in screen.replace(b"\r", b"").split(b"\n") if l and not l.startswith(b"fire debug:")))
            print("screen frames %d" % screen.count(b"\x1e"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
