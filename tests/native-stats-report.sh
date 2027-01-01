#!/usr/bin/env bash
# `forge build --stats --report json` (what spark's Build runs with its Statistics switch, docs/tools/forge.md): every line of stdout is a JSON record,
# the report names <program>.stats.json (output of kind "stats"), and the file says where its sizes come from - gcc/clang: the linker's map ("map"),
# TinyCC: the symbols of the program's object ("object", with a note that the C library is not counted). A file and a project.
#
#   tests/native-stats-report.sh <forge>       (FIRE_TABLES / FIRE_NATIVE_ROOT / FIRE_PACKAGES as for the forge; needs python3, tcc and gcc or clang)
set -u
forge=$(realpath "$1")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
cat > prog.fire <<'EOT'
class Calc {
    public static int Twice(int x) { return x * 2 }
}
print(Calc.Twice(21))
EOT
mkdir -p proj out
cp prog.fire proj/main.fire
printf '{ "format": 1, "name": "P", "type": "exe", "entry": "main.fire" }\n' > proj/P.fireproj
gnu=gcc; command -v gcc > /dev/null 2>&1 || gnu=clang
fails=0
check() {   # <what> <expected Sizes> <forge args...>
    local what=$1 sizes=$2; shift 2
    FIRE_BUILD_TIMES=0 "$forge" build "$@" --stats --report json > report.jsonl 2> err.txt
    local code=$?
    python3 - "$sizes" <<'EOT' || { echo "FAIL $what (exit $code)"; tail -5 err.txt; fails=$((fails + 1)); return; }
import json, sys
want = sys.argv[1]
stats = None
end = None
for line in open("report.jsonl"):
    r = json.loads(line)                       # (every line a record: the statistics do not leak into stdout)
    if r.get("type") == "output" and r.get("kind") == "stats": stats = r["path"]
    if r.get("type") == "end": end = r
assert end and end["ok"], end
assert stats, "no output of kind stats"
s = json.load(open(stats))
assert s["Sizes"] == want, s["Sizes"]
assert want != "object" or "C library" in (s["Note"] or ""), s["Note"]
assert want != "map" or s["Note"] is None, s["Note"]
assert len(s["Code"]) > 0 and len(s["Typing"]) > 0
assert any(f["FireName"] == "Calc.Twice" for f in s["Functions"])
EOT
    echo "ok   $what"
}
check "file, $gnu" map prog.fire --engine native --toolchain $gnu -o out/g
check "file, tcc" object prog.fire --engine native --toolchain tcc -o out/t
check "project, $gnu" map proj/P.fireproj --engine native --toolchain $gnu
check "project, tcc" object proj/P.fireproj --engine native --toolchain tcc
[ $fails -eq 0 ] && echo "native-stats-report: ok" || { echo "native-stats-report: $fails failed"; exit 1; }
