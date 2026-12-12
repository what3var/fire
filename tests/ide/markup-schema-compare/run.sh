#!/bin/sh
# run.sh <forge> <repository root> <out folder>: the legacy table (markupschema.c) against the schema derived from the annotated code, as a reviewed list of differences (expected-diff.txt).
set -e
here=$(cd "$(dirname "$0")" && pwd)
forge=$1; root=$2; out=$3
mkdir -p "$out"
export LC_ALL=C
"$forge" markup-schema --legacy --sort > "$out/legacy.txt"
FIRE_MARKUP_SOURCES="$root/packages" "$forge" markup-schema --derived --sort > "$out/derived.txt"
awk -f "$here/compare.awk" "$out/legacy.txt" "$out/derived.txt" | sort > "$out/records.txt"
awk -f "$here/group.awk" "$out/records.txt" > "$out/diff.txt"
