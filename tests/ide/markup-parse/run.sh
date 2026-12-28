#!/bin/sh
# run.sh <repository root> <out folder> <forge>: the tolerant markup parser (native/forge/markupparse.c) over
#   - every .fxml file of the repository (the templates with their $...$ filled in): a tree and no problem,
#   - mutants of them (mutate.awk: cut at every tag boundary, a stray `<`, a quote, a `>`, an `=` or an end tag less, a value without quotes):
#     a tree and problems - and never a crash or a violated rule of the tree (`INVARIANT`, `forge markup --parse` exits with 1).
# Prints what it checked; a failed check is an exit code other than 0 with the reason on stderr.
here=$(cd "$(dirname "$0")" && pwd)
root=$1; out=$2; forge=$3
rm -rf "$out"; mkdir -p "$out/orig" "$out/mut"
n=0
find "$root" -name '*.fxml' -not -path '*/.git/*' -not -path '*/.claude/*' | sort | while IFS= read -r f; do
    n=$((n + 1))
    sed 's/\$namespaceAttr\$//; s/\$class\$/Demo/g; s/\$name\$/Demo/g' "$f" > "$out/orig/$n.fxml"
done
ls "$out"/orig/*.fxml > "$out/orig.list"
originals=$(wc -l < "$out/orig.list")
[ "$originals" -ge 20 ] || { echo "only $originals .fxml files found" >&2; exit 1; }
"$forge" markup --parse "$out/orig.list" > "$out/orig.out" || { echo "originals: a violated rule or a crash" >&2; cat "$out/orig.out" >&2; exit 1; }
if grep -q 'problems [1-9]' "$out/orig.out"; then echo "an original with a problem:" >&2; grep -B1 -A2 'problems [1-9]' "$out/orig.out" >&2; exit 1; fi
echo "originals ok: $(grep -c ': elements' "$out/orig.out") files, no problem"
i=0
while IFS= read -r f; do
    i=$((i + 1))
    awk -v out="$out/mut" -v base="f$i" -f "$here/mutate.awk" "$f"
done < "$out/orig.list"
find "$out/mut" -name "*.fxml" | sort > "$out/mut.list"   # (more names than fit into one command line)
mutants=$(wc -l < "$out/mut.list")
"$forge" markup --parse "$out/mut.list" > "$out/mut.out" || { echo "mutants: a crash or a violated rule of the tree" >&2; grep INVARIANT "$out/mut.out" | head >&2; exit 1; }
with=$(grep -c 'problems [1-9]' "$out/mut.out")
done_=$(grep -c ': elements' "$out/mut.out")
[ "$done_" -eq "$mutants" ] || { echo "$done_ of $mutants mutants parsed" >&2; exit 1; }
[ "$mutants" -ge 1000 ] && [ "$with" -ge $((mutants / 2)) ] || { echo "too few mutants ($mutants) or too few with problems ($with)" >&2; exit 1; }
echo "mutants ok: $mutants files parsed, $with with problems, no crash, no violated rule"
