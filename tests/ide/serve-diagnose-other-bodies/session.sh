#!/bin/sh
# session.sh <forge> <folder> <log> <step>... - one server: before every diagnose of main.fire a file gets the text a sed expression makes of it
# (`main.fire:s/a/b/`, `main.fire:` is the text of the disk). Prints the items of each diagnose.
forge=$1; dir=$2; log=$3; shift 3
text() { sed "$2" "$dir/$1" | sed 's/\\/\\\\/g; s/"/\\"/g' | awk '{printf "%s\\n", $0}'; }
doc() { printf '{"method":"%s","params":{"path":"%s","version":%s,"text":"%s","project":"k"}}\n' "$1" "$dir/$2" "$3" "$(text "$2" "$4")"; }
{
    printf '{"id":1,"method":"initialize","params":{"debounce":60000}}\n'
    printf '{"method":"project","params":{"key":"k","files":["%s","%s","%s","%s"],"libraries":[]}}\n' "$dir/Shell.fxml" "$dir/bar.fire" "$dir/makers.fire" "$dir/main.fire"
    for f in bar.fire makers.fire main.fire; do doc open $f 1 ''; done
    n=10
    for step in "$@"; do
        doc change "${step%%:*}" $n "${step#*:}"
        printf '{"id":%s,"method":"diagnose","params":{"path":"%s"}}\n' $n "$dir/main.fire"
        n=$((n + 1))
    done
    printf '{"id":2,"method":"shutdown"}\n{"method":"exit"}\n'
} > "$log.in"
"$forge" serve --log "$log" < "$log.in" > "$log.out"
grep '^{"id":[1-9][0-9],' "$log.out" | sort | sed 's/^.*"items"://'
