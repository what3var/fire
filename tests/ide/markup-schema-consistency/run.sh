#!/bin/sh
# run.sh <repository root> <out folder> <forge>: scan the UI packages, ask `forge serve` (markupAttributes) for every class found, compare (compare.awk).
# Writes <out>/actual.txt (what differs between the code and the schema), <out>/serve.out (the answers).
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$1; out=$2; forge=$3
mkdir -p "$out"
awk -f "$here/scan.awk" "$root"/packages/ui/[0-9]*.fire "$root"/packages/ui.docking/*.fire "$root"/packages/ui.code/*.fire > "$out/scan.txt"
awk '$1 == "C" { print $2 }' "$out/scan.txt" | sort -u > "$out/tags.txt"
{
    echo '{"id":1,"method":"initialize","params":{}}'
    awk '{ printf "{\"id\":%d,\"method\":\"markupAttributes\",\"params\":{\"tag\":\"%s\"}}\n", NR + 1, $1 }' "$out/tags.txt"
    echo '{"method":"exit"}'
} > "$out/serve.in"
"$forge" serve < "$out/serve.in" > "$out/serve.out" 2> "$out/serve.err" || true   # (the end of the input: exit code of serve is not what is tested)
awk -f "$here/compare.awk" "$out/tags.txt" "$out/scan.txt" "$out/serve.out" | sort -u > "$out/actual.txt"
