#!/usr/bin/env bash
# `forge build --stats` of a native program and its heap report (docs/tools/forge.md, FIRE_STATS): the build must not crash (the statistics of a function were
# read after the scratch memory of its chunk was gone) and `FIRE_STATS=classes` must name the classes with the most live objects at the end of the program -
# here the Points that a field and a variable keep when `=` gives them a new object (DECISIONS D1/D16: `=` never destroys, `replace` and `delete` do).
#
#   tests/native-heap-stats.sh <forge>       (FIRE_TABLES / FIRE_NATIVE_ROOT / FIRE_PACKAGES as for the forge; needs gcc or clang)
set -u
forge=$(realpath "$1")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
cat > acc.fire <<'EOT'
class Point {
    public int x
    construct(int x) { this.x = x }
}
class Holder {
    public Point p
    public undefined Set(int i) { this.p = new Point(i) }
}
var h = new Holder()
var keep = new Point(0)
for (var i = 0; i < 1000; i++) { h.Set(i); keep = new Point(i) }
print(h.p.x)
EOT
tool=gcc; command -v gcc > /dev/null 2>&1 || tool=clang
"$forge" build acc.fire --engine native --toolchain $tool --stats -o acc > build.log 2>&1 || { echo "FAIL build --stats"; tail -5 build.log; exit 1; }
[ -f acc.stats.json ] || { echo "FAIL no acc.stats.json"; exit 1; }
out=$(FIRE_STATS=classes ./acc 2>&1)
bad=0
check() { if printf '%s\n' "$out" | grep -q -- "$1"; then echo "ok   $2"; else echo "FAIL $2"; bad=1; fi; }
check "^999\$" "the program ran"
check "2002 objects" "the heap report: 2001 Points and a Holder alive at the end"
check "2001 live objects of Point" "FIRE_STATS=classes: the Points that the assignments kept"
check "   1 live objects of Holder" "FIRE_STATS=classes: the Holder"
[ $bad = 0 ] || { echo "$out"; exit 1; }
