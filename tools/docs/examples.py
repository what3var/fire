#!/usr/bin/env python3
"""Checks the fire examples of the documentation: every ```fire block is compiled with `forge diagnostics`, and a block with an error or a warning is reported.
Python 3, standard library only.

  examples.py --forge <forge-c> [--root <repository>] [--store <folder>] [-j <jobs>] [--list] [<file or folder> ...]

Without paths: README.MD and docs/, without docs/spec, the ROADMAP pages and DECISIONS.md. A block is tried alone, then with the imports of the blocks before it on
its page, then after the last block before it, the last two, ... and all (those without a marker): it is good when one of these programs has no error and no
warning in the block. An xml block with `Class="Name"` before it is the file that its `#include "Name.fxml"` names. The words behind `fire` in the info string of a block say what it is:

  ```fire                     a program, alone or after the blocks before it: no error, no warning
  ```fire fragment            a piece of a program: names from elsewhere may be missing; any other error and every warning is reported
  ```fire outline             signatures or a sketch with `...`: not compiled
  ```fire error E4027 TC012   shows what the compiler says: exactly these codes (errors and warnings) must occur

A marker that is not needed (a fragment that is a program) is reported as well. The packages are those of the repository: they are installed into a temporary
folder (--store keeps them in <folder>, the next run installs only what changed). Prints `<file>:<line>: <message>` for each problem and the line
`<n> examples, <m> wrong`; --list prints every block with the program that was good. The exit code is 1 when one is wrong, else 0 (2: wrong command line, or
the packages could not be installed). The test: tests/ide/docs-examples (docs/README.md, "About these pages")."""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

FENCE = re.compile(r"^( *)(`{3,}|~{3,})\s*(.*?)\s*$")
IMPORT = re.compile(r'^\s*#import\s+"[^"]+".*$', re.M)
INCLUDE = re.compile(r'#include\s+"([\w.-]+\.fxml)"')
DIAGNOSTIC = re.compile(r"\b(error|warning) ([A-Z]+\d+): (.*)")
LINE = re.compile(r"\(line (\d+)\)\s*$")
POSITION = re.compile(r"\((\d+)(?:,\d+)?\): (?:error|warning) ")
CODE = re.compile(r"^[A-Z]+\d+$")
# what the compiler says of a name it does not know (docs/tools/errors.md); E2000, E2002, E2006 are a file or a package that is not there
UNKNOWN = {"E4022", "E4044", "E4016", "E4030", "E4009", "E4036", "E4039", "E4025", "E2000", "E2002", "E2006"}
KINDS = ("fragment", "outline", "error")


class Block:
    def __init__(self, page, line, words, text, markup):
        self.page, self.line, self.text, self.markup = page, line, text, markup
        self.kind = words[0] if words else ""
        self.codes = set(words[1:])
        self.bad_marker = ""
        if self.kind and self.kind not in KINDS:
            self.bad_marker = "unknown word '%s' after 'fire' (known: fragment, outline, error <codes>)" % self.kind
        elif self.kind == "error" and (not self.codes or not all(CODE.match(c) for c in self.codes)):
            self.bad_marker = "'fire error' names the codes that occur: ```fire error E4027 TC012"
        elif self.kind in ("fragment", "outline") and self.codes:
            self.bad_marker = "nothing follows 'fire %s'" % self.kind
        self.tries = []      # the programs: (name, what stands before the block)
        self.best = None     # (problems, name): the fewest problems of a try
        self.done = False


def blocks_of(path, page):
    """The fire blocks of a page, each with the programs it is tried in."""
    with open(path, encoding="utf-8", errors="replace") as f:
        lines = f.read().split("\n")
    result, before, imports, markup, i = [], [], [], [], 0
    while i < len(lines):
        m = FENCE.match(lines[i])
        if not m:
            i += 1
            continue
        indent, fence, info = len(m.group(1)), m.group(2), m.group(3).split()
        j, body = i + 1, []
        while j < len(lines) and not (lines[j].strip().startswith(fence) and not lines[j].strip().strip(fence[0])):
            body.append(lines[j][min(indent, len(lines[j]) - len(lines[j].lstrip(" "))):])
            j += 1
        text = "\n".join(body) + "\n"
        if info and info[0] in ("xml", "fxml", "html"):
            markup = [text] + markup
        elif info and info[0] == "fire":
            b = Block(page, i + 2, info[1:], text, markup)
            own = "\n".join(imports) + "\n" if imports else ""
            seen = [("alone", "")]
            for count in (0, 1, 2, 3, 4, 5, 6, len(before)):
                prefix = own + "".join(before[len(before) - min(count, len(before)):])
                if prefix not in [p for _, p in seen]:
                    seen.append(("with the imports of the page" if not count else "after %d of the blocks before it" % min(count, len(before)), prefix))
            b.tries = seen
            result.append(b)
            for line in IMPORT.findall(text) if b.kind in ("", "fragment") else []:
                if line.strip() not in imports:
                    imports.append(line.strip())
            if not b.kind:
                before.append(IMPORT.sub("", text))
        i = j + 1
    return result


def judge(block, prefix, output):
    """What is wrong with a block that was compiled behind `prefix`: (weight, message, line in the page) of each problem."""
    head, found = prefix.count("\n"), []
    for text in output.split("\n"):
        m = DIAGNOSTIC.search(text)
        if not m:
            continue
        severity, code, message = m.groups()
        at = LINE.search(text) or POSITION.search(text)
        line = int(at.group(1)) if at else 0
        inside = not line or line > head
        if not inside and severity == "warning":
            continue
        where = block.line + (line - head - 1 if line and inside else 0)
        found.append((severity, code, "%s %s: %s" % (severity, code, LINE.sub("", message).strip()), where))
    if block.kind == "error":
        problems = [(2, "%s occurs, but the marker does not name it" % message, where) for _, code, message, where in found if code not in block.codes]
        return problems + [(3, "%s does not occur" % code, block.line) for code in sorted(block.codes - {f[1] for f in found})]
    if block.kind == "fragment":
        return [(3, message, where) for _, code, message, where in found if code not in UNKNOWN]
    return [(1 if severity == "warning" else 2 if code in UNKNOWN else 3, message, where) for severity, code, message, where in found]


def compile_all(forge, env, folder, jobs, programs):
    """The output of `forge diagnostics` for each program (a text, and the markup it may include): `jobs` processes, each with its part of the list."""
    outputs, running = [""] * len(programs), []
    shutil.rmtree(folder, ignore_errors=True)
    for n, (text, markup) in enumerate(programs):
        d = os.path.join(folder, str(n))
        os.makedirs(d)
        with open(os.path.join(d, "example.fire"), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        for name in INCLUDE.findall(text):
            named = re.compile(r'\sClass="(?:\w+\.)*%s"|<!-- %s\b' % (re.escape(name[:-5]), re.escape(name)))
            found = next((x for x in markup if named.search(x)), None)
            if found:
                with open(os.path.join(d, name), "w", encoding="utf-8", newline="\n") as f:
                    f.write(found)
    for k in range(min(jobs, len(programs))):
        part = list(range(k, len(programs), jobs))
        out, names = os.path.join(folder, "out%d" % k), os.path.join(folder, "list%d" % k)
        os.makedirs(out)
        with open(names, "w", encoding="utf-8", newline="\n") as f:
            f.write("".join("%s/%d/example.fire\n" % (folder.replace("\\", "/"), n) for n in part))
        running.append((part, out, subprocess.Popen([forge, "diagnostics", "--list", names, "--out", out], env=env, cwd=folder, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)))
    for part, out, process in running:
        said = process.communicate()[1].decode("utf-8", "replace").strip()
        files = sorted(os.listdir(out), key=lambda name: int(name.split(".")[0]))
        if len(files) != len(part):
            raise RuntimeError("forge diagnostics --list wrote %d of %d outputs (exit code %d) %s" % (len(files), len(part), process.returncode, said))
        for n, name in zip(part, files):
            with open(os.path.join(out, name), encoding="utf-8", errors="replace") as f:
                outputs[n] = f.read()
    return outputs


def install(root, forge, work, store):
    """A distribution in small - forge, and its native/ and Source/ are those of the repository - that installs the packages into the store."""
    dist = os.path.join(work, "dist")
    program = os.path.join(dist, "forge.exe" if os.name == "nt" else "forge")
    os.makedirs(dist)
    shutil.copy2(forge, program)
    for name, source in (("native", "native"), ("Source", "packages")):
        try:
            os.symlink(os.path.join(root, source), os.path.join(dist, name), target_is_directory=True)
        except OSError:      # (Windows without the right to make links)
            shutil.copytree(os.path.join(root, source), os.path.join(dist, name))
    env = {k: v for k, v in os.environ.items() if not k.startswith("FIRE_")}
    env.update(FIRE_PACKAGES=store, FIRE_MARKUP_SOURCES=os.path.join(root, "packages"), LC_ALL="C")
    r = subprocess.run([program, "install-standard"], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode != 0 or not os.path.isdir(os.path.join(store, "fire-ui")):
        raise RuntimeError("the packages could not be installed\n" + r.stdout.decode("utf-8", "replace"))
    return program, env


def pages_of(root, paths):
    if not paths:
        paths = [p for p in (os.path.join(root, "README.MD"), os.path.join(root, "docs")) if os.path.exists(p)]
        skip = lambda name: name.startswith("docs/spec/") or re.match(r"docs/(.*/)?(ROADMAP\w*|roadmap|DECISIONS)\.md$", name)
    else:
        skip = lambda name: False
    files = []
    for p in paths:
        if os.path.isdir(p):
            files += [os.path.join(d, f) for d, _, names in os.walk(p) for f in names if f.lower().endswith(".md")]
        else:
            files.append(p)
    named = sorted((os.path.relpath(f, root).replace("\\", "/"), f) for f in files)
    return [(name, f) for name, f in named if not skip(name)]


def main():
    a = argparse.ArgumentParser(prog="examples.py", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--forge", required=True)
    a.add_argument("--root", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    a.add_argument("--store")
    a.add_argument("-j", type=int, default=min(4, os.cpu_count() or 1), dest="jobs")
    a.add_argument("--list", action="store_true")
    a.add_argument("paths", nargs="*")
    o = a.parse_args()
    root, forge = os.path.realpath(o.root), os.path.abspath(o.forge)
    for p in [forge] + o.paths:
        if not os.path.exists(p):
            print("examples: no such file or folder: %s" % p, file=sys.stderr)
            return 2
    blocks = [b for page, path in pages_of(root, o.paths) for b in blocks_of(path, page)]
    work = os.path.realpath(tempfile.mkdtemp(prefix="fire-examples-"))
    try:
        program, env = install(root, forge, work, os.path.abspath(o.store) if o.store else os.path.join(work, "store"))
        for step in range(max([len(b.tries) for b in blocks] or [0])):
            todo = [b for b in blocks if not b.done and not b.bad_marker and b.kind != "outline" and step < len(b.tries)]
            if not todo:
                break
            outputs = compile_all(program, env, os.path.join(work, "run"), max(1, o.jobs), [(b.tries[step][1] + b.text, b.markup) for b in todo])
            for b, output in zip(todo, outputs):
                name, prefix = b.tries[step]
                if b.kind == "fragment" and not DIAGNOSTIC.search(output):
                    b.best, b.done = ([(3, "a program without an error (%s): it needs no 'fragment'" % name, b.line)], name), True
                    continue
                problems = judge(b, prefix, output)
                weight = lambda p: (max([x[0] for x in p] or [0]), len(p))
                if b.best is None or weight(problems) < weight(b.best[0]):
                    b.best = (problems, name)
                b.done = not problems and b.kind != "fragment"      # (a fragment goes on: is it a program after the blocks before it?)
    except RuntimeError as e:
        print("examples: %s" % e, file=sys.stderr)
        return 2
    finally:
        shutil.rmtree(work, ignore_errors=True)
    wrong = 0
    for b in blocks:
        problems = [(3, b.bad_marker, b.line)] if b.bad_marker else b.best[0] if b.best else []
        wrong += bool(problems)
        for _, message, line in problems:
            print("%s:%d: %s" % (b.page, line, message))
        if o.list and not problems:
            print("%s:%d: ok (%s)" % (b.page, b.line, "not compiled" if b.kind == "outline" else b.best[1] if b.kind != "fragment" else "fragment"))
    print("%d examples, %d wrong" % (len(blocks), wrong))
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
