#!/usr/bin/env python3
"""Checks the relative links of the documentation: that the file a link names is there and, for a link to a markdown file with a `#fragment`, that the fragment
is a heading (or an explicit <a id="...">) of that file. Python 3, standard library only.

  linkcheck.py [--root <repository>] [<file or folder> ...]

Without paths: the folder docs/ and README.MD of the repository. A link is `[text](target)` or `![alt](target)` or a reference definition `[label]: target`; the
ones inside code (fenced blocks, `inline code`) are not links. Targets with a scheme (https:, mailto:) are not looked at. The anchor of a heading is made as
GitHub does and as the Markdown preview of spark does: lower case, backticks and the characters that are no letter, digit, `_`, `-` or space removed,
spaces to `-`; a heading that repeats gets `-1`, `-2` ... Prints `<file>:<line>: missing file|anchor <target>` for each broken link and the line
`<n> files, <m> broken`; the exit code is 1 when a link is broken, else 0 (2: wrong command line). The test: tests/ide/docs-links (docs/README.md, "About these pages")."""
import os
import re
import sys
import urllib.parse

INLINE = re.compile(r"""\]\(\s*(<[^>]*>|[^)\s]+)(?:\s+(?:"[^"]*"|'[^']*'))?\s*\)""")
DEFINITION = re.compile(r"^\s{0,3}\[[^\]]+\]:\s*(<[^>]*>|\S+)")
# an element of a canvas ([tree]: <dock=left w=280>, docs/tools/notes.md): no link, but its src= is one
ELEMENT = re.compile(r"^\s{0,3}\[(?:container|tree|sketch|line|rect|ellipse|path|text|/[a-z]*)\]:\s*<([^>]*)>")
SOURCE = re.compile(r"""(?:^|\s)src=("[^"]*"|\S+)""")
HEADING = re.compile(r"^ {0,3}#{1,6}[ \t]+(.*?)[ \t]*#*[ \t]*$")
EXPLICIT = re.compile(r"""<a\s+[^>]*?(?:name|id)\s*=\s*["']([^"']+)["']""", re.I)
FENCE = re.compile(r"^ {0,3}(```|~~~)")
INLINE_CODE = re.compile(r"(`+)(?:(?!\1).)+?\1")
SCHEME = re.compile(r"^[A-Za-z][A-Za-z0-9+.-]*:")


def slug(heading):
    h = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", heading)
    h = re.sub(r"`([^`]*)`|<[^>]+>", lambda m: m.group(1) or "", h)   # code stays as text, a tag goes
    h = h.replace("*", "")
    h = h.strip().lower()
    h = re.sub(r"[^\w\- ]", "", h, flags=re.U)
    return h.replace(" ", "-")


def lines_of(path):
    """(number, text, in_code): the lines of a file, with whether a fenced block holds them (the fences themselves count as code)."""
    fence = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for number, line in enumerate(f, 1):
            line = line.rstrip("\r\n")
            m = FENCE.match(line)
            if fence is None and m:
                fence = m.group(1)
                yield number, line, True
            elif fence is not None:
                if m and m.group(1) == fence:
                    fence = None
                yield number, line, True
            else:
                yield number, line, False


_anchors = {}


def anchors(path):
    if path not in _anchors:
        found, seen = set(), {}
        for _, line, code in lines_of(path):
            if code:
                continue
            m = HEADING.match(line)
            if m:
                s = slug(m.group(1))
                n = seen.get(s, 0)
                seen[s] = n + 1
                found.add(s if n == 0 else "%s-%d" % (s, n))
            for e in EXPLICIT.finditer(line):
                found.add(e.group(1))
        _anchors[path] = found
    return _anchors[path]


def targets(line):
    text = INLINE_CODE.sub("", line)
    for m in INLINE.finditer(text):
        yield m.group(1)
    m = ELEMENT.match(text)
    if m:
        source = SOURCE.search(m.group(1))
        if source:
            yield source.group(1).strip('"')
        return
    m = DEFINITION.match(text)
    if m:
        yield m.group(1)


def check(path, root, report):
    broken = 0
    shown = os.path.relpath(path, root).replace(os.sep, "/")
    for number, line, code in lines_of(path):
        if code:
            continue
        for url in targets(line):
            if url.startswith("<") and url.endswith(">"):
                url = url[1:-1]
            if SCHEME.match(url):
                continue
            where, _, fragment = url.partition("#")
            where = urllib.parse.unquote(where)
            target = path if where == "" else os.path.normpath(os.path.join(os.path.dirname(path), where))
            if not os.path.exists(target):
                report("%s:%d: missing file %s" % (shown, number, url))
                broken += 1
            elif fragment and os.path.isfile(target) and target.lower().endswith(".md"):
                if urllib.parse.unquote(fragment).lower() not in anchors(target):
                    report("%s:%d: missing anchor %s" % (shown, number, url))
                    broken += 1
    return broken


def markdown_files(path):
    if os.path.isfile(path):
        return [path]
    found = []
    for folder, names, files in os.walk(path):
        names[:] = sorted(n for n in names if not n.startswith("."))
        found += [os.path.join(folder, f) for f in sorted(files) if f.lower().endswith(".md")]
    return found


def main(argv):
    root, paths, i = None, [], 0
    while i < len(argv):
        if argv[i] == "--root" and i + 1 < len(argv):
            root = argv[i + 1]
            i += 2
        elif argv[i] in ("-h", "--help") or argv[i].startswith("--"):
            print(__doc__)
            return 0 if argv[i] in ("-h", "--help") else 2
        else:
            paths.append(argv[i])
            i += 1
    root = os.path.abspath(root or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    if not paths:
        paths = [p for p in (os.path.join(root, "docs"), os.path.join(root, "README.MD")) if os.path.exists(p)]
    files = []
    for p in paths:
        p = p if os.path.isabs(p) else os.path.join(root, p) if not os.path.exists(p) else os.path.abspath(p)
        if not os.path.exists(p):
            print("linkcheck: no such file or folder: %s" % p, file=sys.stderr)
            return 2
        files += markdown_files(p)
    broken = sum(check(f, root, print) for f in files)
    print("%d files, %d broken" % (len(files), broken))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
