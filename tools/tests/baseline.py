#!/usr/bin/env python3
"""The test baseline of tests/baseline/ (see tests/baseline/README.md).

  baseline.py convert <conformance log>... -o <file> --run <name> --command <text> [--env <text>]... [--group <g>]... [--exclude-group <g>]...
      turns the output of `forge conformance ... --list` into one line per case, `<group>/<case>[ [engine]] <right|wrong|skip|other>[ - <reason>]`,
      sorted, under a header of `#` lines (run, command, environment) - no times, dates, pids or temporary paths, so two runs diff line by line.
  baseline.py compare <old> <new>
      the cases whose verdict changed (newly wrong, newly right, other changes, cases that came or went); exit code 1 when a case is newly wrong.
  baseline.py bench-compare <old benchmarks.txt> <new benchmarks.txt>
      the CPU times of the cells of both files side by side with new/old.
"""
import re
import sys

VERDICT = {"OK": "right", "FAIL": "wrong", "SKIP": "skip", "WIN": "other"}
# (a wrong case without an engine is "FAIL <case>: <mode>" - the colon is not part of the name)
LINE = re.compile(r"^(OK|FAIL|SKIP|WIN)\s+(\S+?):?(?=\s|$)( \[[a-z]+\])?(.*)$")
TEMP = re.compile(r"(/tmp|/var/folders|[A-Za-z]:\\Users\\[^\\]+\\AppData\\Local\\Temp)[^\s:'\"]*")


def clean(text):
    """A reason without what changes from run to run: temporary paths, times, numbers of seconds."""
    text = TEMP.sub("<tmp>", text)
    text = re.sub(r"\b\d+(\.\d+)? ?(ms|s)\b", "<t>", text)
    return " ".join(text.split())[:160]


def parse(paths):
    # (a case that was right only at its second try counts as right: whether it needed one changes from run to run)
    cases, current = {}, None
    for path in paths:
        with open(path, encoding="utf-8", errors="replace") as f:
            for raw in f:
                line = raw.rstrip("\n")
                m = LINE.match(line)
                if m:
                    word, case, engine, rest = m.group(1), m.group(2), (m.group(3) or "").strip(), m.group(4)
                    key = case + (" " + engine if engine else "")
                    reason = ""
                    if word == "SKIP":
                        reason = rest.lstrip(": ")
                    elif word == "FAIL":
                        reason = rest.lstrip(":").strip()
                    cases[key] = [VERDICT[word], clean(reason)]
                    current = key if word == "FAIL" else None
                    continue
                if current is not None:
                    # the first error code in the details of a wrong case (E2000: a package is not installed, ...) is its short reason
                    code = re.search(r"\b([EW]\d{4})\b", line)
                    if code and code.group(1) not in cases[current][1]:
                        cases[current][1] = clean((cases[current][1] + " " + code.group(1)).strip())
                        current = None
    return cases


def group_of(key):
    return key.split("/", 1)[0]


def convert(args):
    logs, out, run, command, env, groups, exclude = [], None, "", "", [], [], []
    i = 0
    while i < len(args):
        a = args[i]
        if a in ("-o", "--run", "--command", "--env", "--group", "--exclude-group"):
            v = args[i + 1]
            i += 2
            if a == "-o": out = v
            elif a == "--run": run = v
            elif a == "--command": command = v
            elif a == "--env": env.append(v)
            elif a == "--group": groups.append(v)
            else: exclude.append(v)
            continue
        logs.append(a)
        i += 1
    if not logs or not out:
        sys.exit(__doc__)
    cases = parse(logs)
    keys = sorted(k for k in cases if (not groups or group_of(k) in groups) and group_of(k) not in exclude)
    counts = {}
    for k in keys:
        counts[cases[k][0]] = counts.get(cases[k][0], 0) + 1
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("# run: %s\n" % run)
        f.write("# command: %s\n" % command)
        for e in env:
            f.write("# env: %s\n" % e)
        f.write("# counts: %s\n" % ", ".join("%d %s" % (counts[v], v) for v in ("right", "wrong", "skip", "other") if v in counts))
        for k in keys:
            verdict, reason = cases[k]
            f.write("%s %s%s\n" % (k, verdict, " - " + reason if reason else ""))
    print("%s: %d cases (%s)" % (out, len(keys), ", ".join("%d %s" % (n, v) for v, n in sorted(counts.items()))))


def load(path):
    cases = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            head, _, reason = line.partition(" - ")
            parts = head.rsplit(" ", 1)
            cases[parts[0]] = (parts[1], reason)
    return cases


def compare(old_path, new_path):
    old, new = load(old_path), load(new_path)
    sections = {"newly wrong": [], "newly right": [], "changed": [], "new cases": [], "gone": []}
    for k in sorted(set(old) | set(new)):
        if k not in old:
            sections["new cases"].append("%s %s" % (k, new[k][0]))
        elif k not in new:
            sections["gone"].append("%s (was %s)" % (k, old[k][0]))
        elif old[k][0] != new[k][0]:
            name = "newly wrong" if new[k][0] == "wrong" else "newly right" if old[k][0] == "wrong" and new[k][0] == "right" else "changed"
            sections[name].append("%s: %s -> %s%s" % (k, old[k][0], new[k][0], " - " + new[k][1] if new[k][1] else ""))
    for name, items in sections.items():
        print("%s: %d" % (name, len(items)))
        for item in items:
            print("  " + item)
    return 1 if sections["newly wrong"] else 0


def load_bench(path):
    cells = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            parts = line.split()
            if len(parts) >= 3 and re.match(r"^[0-9.]+$", parts[2]):
                cells[(parts[0], parts[1])] = float(parts[2])
    return cells


def bench_compare(old_path, new_path):
    old, new = load_bench(old_path), load_bench(new_path)
    print("%-10s %-18s %10s %10s %8s" % ("benchmark", "column", "old ms", "new ms", "new/old"))
    for k in sorted(set(old) & set(new)):
        print("%-10s %-18s %10.0f %10.0f %8.2f" % (k[0], k[1], old[k], new[k], new[k] / old[k] if old[k] else 0))
    return 0


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd, args = sys.argv[1], sys.argv[2:]
    if cmd == "convert":
        convert(args)
    elif cmd == "compare" and len(args) == 2:
        sys.exit(compare(*args))
    elif cmd == "bench-compare" and len(args) == 2:
        sys.exit(bench_compare(*args))
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
