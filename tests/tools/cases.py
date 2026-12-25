#!/usr/bin/env python3
"""The expected files of the cases (docs/tools/testing.md "The cases as files").

  cases.py record <forge> <folder of a group>

writes .expected and .diagnostics next to every case of the folder as this forge gives them."""
import os, subprocess, sys

def record(forge, folder):
    """What forge says about the cases of a folder, written next to them: the output (.expected) and everything on the error output - warnings, errors, an
    exception nothing catches - (.diagnostics). For the groups whose cases are about the messages of the compiler; look at the files before you check them in."""
    n = 0
    for f in sorted(os.listdir(folder)):
        if not f.endswith('.fire'): continue
        tail = open(os.path.join(folder, f), encoding='utf-8', newline='').read().split('\n')[-12:]
        args = [forge, 'run', f]
        for l in tail:
            if l.startswith('//# types: '): args += ['--types', l[len('//# types: '):]]
            if l.startswith('//# modes: '): args += ['-m', l[len('//# modes: '):].split(' ')[0].upper()]
        try: r = subprocess.run(args, capture_output=True, cwd=folder, timeout=120)
        except subprocess.TimeoutExpired: print('timeout: ' + f); continue
        # (what forge says about its own work - a library it builds on first use - is not about the program)
        stderr = b''.join(l for l in r.stderr.splitlines(True) if not l.startswith((b'Building the native part of ', b'Installing the standard package ')))
        for ext, data in (('.expected', r.stdout), ('.diagnostics', stderr)):
            path = os.path.join(folder, f[:-5] + ext)
            if not os.path.exists(path) or open(path, 'rb').read() != data: open(path, 'wb').write(data); n += 1
    print(f'{folder}: {n} files written')

if __name__ == '__main__':
    if len(sys.argv) != 4 or sys.argv[1] != 'record': sys.exit(__doc__)
    record(os.path.abspath(sys.argv[2]), sys.argv[3])
