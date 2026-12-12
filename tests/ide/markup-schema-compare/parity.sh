#!/bin/sh
# parity.sh <forge> <repository root> <out folder>: the script generated from every .fxml of the repository (not the templates) with the table and with the derived schema (FIRE_FXML_SCHEMA=derived) is the same; the arguments of `new X(...)` are not compared (the table writes `("", 0, 0)` where the code says `("")`)
set -e
forge=$1; root=$2; out=$3
export LC_ALL=C
mkdir -p "$out"
( cd "$root" && find . -name '*.fxml' -not -path '*/templates/*' -not -path '*/out/*' -not -path './.claude/*' -not -path '*/bin/*' | sort | sed "s|^\./|$root/|" ) > "$out/list.txt"
test -s "$out/list.txt"
rm -rf "$out/legacy" "$out/derived" "$out/n-legacy" "$out/n-derived"
"$forge" markup --list "$out/list.txt" --out "$out/legacy" > /dev/null
FIRE_FXML_SCHEMA=derived FIRE_MARKUP_SOURCES="$root/packages" "$forge" markup --list "$out/list.txt" --out "$out/derived" > /dev/null
for d in legacy derived; do
    mkdir -p "$out/n-$d"
    for f in "$out/$d"/*; do sed -E 's/(var e[0-9]+ = new [A-Za-z.]+)\(.*\)$/\1/' "$f" > "$out/n-$d/$(basename "$f")"; done
done
test "$(ls "$out/n-legacy" | wc -l)" -ge 20
diff -r "$out/n-legacy" "$out/n-derived"
