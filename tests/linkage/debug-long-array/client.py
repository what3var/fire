#!/usr/bin/env python3
"""client.py LINE -- <command>: runs a program under the debug protocol (docs/spec/NATIVE_DEBUG_PROTOCOL.md, tcp), stops at LINE and opens the globals: an
array of more than 1000 elements comes in parts, a part is opened like an array. Prints what it saw."""
import json
import os
import socket
import subprocess
import sys

line, command = int(sys.argv[1]), sys.argv[3:]
server = socket.create_server(("127.0.0.1", 0))
server.settimeout(60)
env = dict(os.environ, FIRE_DEBUG="tcp:127.0.0.1:%d;token=T" % server.getsockname()[1])
program = subprocess.Popen(command, env=env, stdout=subprocess.PIPE)
conn = server.accept()[0]
conn.settimeout(60)
stream = conn.makefile("rw", encoding="utf-8", newline="\n")
events, number = [], 0


def read():
    text = stream.readline()
    return json.loads(text) if text else {"event": "exited"}


def ask(cmd, **fields):
    global number
    number += 1
    stream.write(json.dumps(dict(fields, id=number, cmd=cmd)) + "\n")
    stream.flush()
    while True:
        m = read()
        if m.get("re") == number:
            return m
        events.append(m)


def wait(name):
    while True:
        m = events.pop(0) if events else read()
        if m.get("event") in (name, "exited"):
            return m


hello = wait("hello")
wait("stopped")
ask("breakpoints", breakpoints=[[hello["firstUserSource"], line]])
ask("continue")
print("stopped at", wait("stopped").get("line"))
values = {v["name"]: v for v in ask("globals")["variables"]}


def show(v):
    print(v["name"], v["kind"], v["display"], *(["+"] if v.get("expandable") else []))


def expand(v):
    return ask("expand", ref=v["ref"])["children"]


for name in ("numbers", "small", "few"):
    show(values[name])
    parts = expand(values[name])
    print(len(parts), "children")
    for p in parts[:3]:
        show(p)
    last = parts[-1]
    if last.get("expandable"):
        inside = expand(last)
        print(len(inside), "in the last part")
        show(inside[100])
        show(inside[-1])
        print("set", ask("set", thread=1, ref=inside[-1]["ref"], value="5").get("ok"), [c["display"] for c in expand(last)[-1:]])
ask("continue")
wait("exited")
print("output", program.stdout.read().decode().strip())
print("exit", program.wait(60))
