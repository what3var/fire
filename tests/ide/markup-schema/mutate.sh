#!/bin/sh
# mutate.sh <forge> <repository root> <out folder>: three changes of the annotated sources (a copy), each one must change the derived schema: <out>/add.txt, rename.txt, drop.txt
set -e
forge=$1; root=$2; out=$3
export LC_ALL=C
for m in add rename drop; do
    rm -rf "$out/$m"; mkdir -p "$out/$m"
    for p in windows ui ui.docking ui.code ui.host markdown circuits.ui; do cp -r "$root/packages/$p" "$out/$m/$p"; done
done
f=ui/30_controls.fire
# a new public field of a [Markup] class
sed 's/^        public bool WordWrap = false$/&\n        public int Extra = 0/' "$root/packages/$f" > "$out/add/$f"
# a renamed public field
sed 's/^        public bool WordWrap = false$/        public bool WrapWords = false/' "$root/packages/$f" > "$out/rename/$f"
# [Markup] dropped
sed '/^    \[Markup\]$/{N;s/^    \[Markup\]\n\(    class Label : Element\)/\1/;}' "$root/packages/$f" > "$out/drop/$f"
for m in add rename drop; do
    FIRE_MARKUP_SOURCES="$out/$m" "$forge" markup-schema --sort > "$out/$m.txt"
done
