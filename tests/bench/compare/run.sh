#!/usr/bin/env bash
# Cross-language comparison benchmark (see README.md). Builds every program, runs each REPS times, keeps the minimum CPU time (user+sys),
# checks the checksums against C and writes results/raw.tsv and results/table.md.
#
#   tests/bench/compare/run.sh [-r reps] [-b "fib loop"] [-l "c rs fire-vm"] [--dist <fire dist>] [--report-only]
#
# Languages: c rs java cs node py rb php fire-vm fire-native, and fire native by C compiler (only with -l): fire-native-O0 fire-native-tcc.  Needs for fire a dist (native/forge/package-dist.sh <dir>): FIRE_DIST or --dist,
# else out/spark (`make`, build.bat), else src/ember/bin/dist, else it is built into build/dist (about 5 minutes).
set -u
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
B=$here/build; R=$here/results; S=$here/src
REPS=${REPS:-5}; REPS_SLOW=${REPS_SLOW:-3}   # the slow ones (py rb php fire-vm) are run REPS_SLOW times
ALLLANGS="c rs java cs node py rb php fire-vm fire-native"
CCLANGS="fire-native-O0 fire-native-tcc"   # fire native by C compiler: gcc -O0, TinyCC (not in the default run; the reference stays C with gcc -O2)
ALLBENCH="hello fib loop float array list alloc method lambda string"
langs=$ALLLANGS; benches=$ALLBENCH; dist=${FIRE_DIST:-}; report_only=0
while [ $# -gt 0 ]; do
    case "$1" in
        -r) REPS=$2; shift 2 ;;
        -b) benches=$2; shift 2 ;;
        -l) langs=$2; shift 2 ;;
        --dist) dist=$2; shift 2 ;;
        --report-only) report_only=1; shift ;;
        *) sed -n '2,8p' "$0"; exit 2 ;;
    esac
done
export JAVA_TOOL_OPTIONS= DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1 FIRE_BUILD_JOBS=${FIRE_BUILD_JOBS:-1}
mkdir -p "$B" "$R"

ext() { case $1 in c) echo c;; rs) echo rs;; java) echo java;; cs) echo cs;; node) echo js;; py) echo py;; rb) echo rb;; php) echo php;; fire-*) echo fire;; esac; }
srcdir() { case $1 in node) echo js;; fire-*) echo fire;; *) echo "$1";; esac; }
srcname() { if [ "$1" = java ]; then echo "${2^}_"; else echo "$2"; fi; }   # Java: class names Fib_, Loop_, ...
have() { case $1 in
    c) command -v gcc;; rs) command -v rustc;; java) command -v javac;; cs) command -v dotnet;; node) command -v node;;
    py) command -v python3;; rb) command -v ruby;; php) command -v php;; fire-native-tcc) command -v tcc && [ -x "${dist:-/nonexistent}/forge" ];; fire-*) [ -x "${dist:-/nonexistent}/forge" ] && echo ok;; esac >/dev/null 2>&1; }

# sizes
declare -A SN SM
while read -r b n m; do [ -z "${b:-}" ] || [ "${b:0:1}" = "#" ] || { SN[$b]=$n; SM[$b]=$m; }; done < "$here/sizes.conf"

# --- fire dist
if [ $report_only = 0 ] && [[ " $langs " == *" fire-"* ]]; then
    if [ -z "$dist" ]; then
        if [ -x "$repo/out/spark/forge" ]; then dist=$repo/out/spark
        elif [ -x "$repo/src/ember/bin/dist/forge" ]; then dist=$repo/src/ember/bin/dist
        else dist=$B/dist; [ -x "$dist/forge" ] || "$repo/native/forge/package-dist.sh" "$dist" || exit 1; fi
    fi
    echo "fire dist: $dist"
fi

# --- build one (lang, bench): prepares $B/<lang>/<bench>.<...> and prints the command to run on stdout; empty = failed
prep() { # lang bench -> writes $B/$lang/$bench.cmd
    local l=$1 b=$2 d=$B/$1 sd; sd=$(srcdir "$l"); local sn; sn=$(srcname "$l" "$b"); local e; e=$(ext "$l")
    local in=$S/$sd/$sn.$e out=$d/$sn.$e
    mkdir -p "$d"; rm -f "$d/$b.cmd"
    [ -f "$in" ] || return 1
    sed "s/@N@/${SN[$b]:-0}/g;s/@M@/${SM[$b]:-0}/g" "$in" > "$out"
    local log=$d/$b.buildlog
    case $l in
        c)  gcc -O2 -o "$d/$b" "$out" -lm >"$log" 2>&1 && echo "$d/$b" > "$d/$b.cmd" ;;
        rs) rustc -O -o "$d/$b" "$out" >"$log" 2>&1 && echo "$d/$b" > "$d/$b.cmd" ;;
        java) mkdir -p "$d/cls" && javac -d "$d/cls" "$out" >"$log" 2>&1 && echo "java -cp $d/cls $sn" > "$d/$b.cmd" ;;
        cs) mkdir -p "$d/$b" && cp "$out" "$d/$b/$b.cs" && cat > "$d/$b/$b.csproj" <<P
<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>Exe</OutputType><TargetFramework>net10.0</TargetFramework>
<ImplicitUsings>disable</ImplicitUsings><Nullable>disable</Nullable><InvariantGlobalization>true</InvariantGlobalization><UseAppHost>false</UseAppHost><SelfContained>false</SelfContained>
<AssemblyName>$b</AssemblyName></PropertyGroup></Project>
P
            dotnet build -c Release -o "$d/$b/out" "$d/$b/$b.csproj" >"$log" 2>&1 && echo "dotnet $d/$b/out/$b.dll" > "$d/$b.cmd" ;;
        node) echo "node $out" > "$d/$b.cmd" ;;
        py) echo "python3 $out" > "$d/$b.cmd" ;;
        rb) echo "ruby $out" > "$d/$b.cmd" ;;
        php) echo "php $out" > "$d/$b.cmd" ;;
        fire-vm) "$dist/forge" bytecode "$out" -o "$d/$b.fbc" -m RELEASE >"$log" 2>&1 && echo "$dist/fire $d/$b.fbc" > "$d/$b.cmd" ;;
        fire-native) "$dist/forge" build "$out" --engine native -m RELEASE --toolchain "${FIRE_BENCH_TOOLCHAIN:-gcc}" -o "$d/$b" >"$log" 2>&1 && echo "$d/$b" > "$d/$b.cmd" ;;
        fire-native-O0) "$dist/forge" build "$out" --engine native -m RELEASE --toolchain gcc-O0 --config "$here/gcc-O0.native.json" -o "$d/$b" >"$log" 2>&1 && echo "$d/$b" > "$d/$b.cmd" ;;
        fire-native-tcc) "$dist/forge" build "$out" --engine native -m RELEASE --toolchain tcc -o "$d/$b" >"$log" 2>&1 && echo "$d/$b" > "$d/$b.cmd" ;;
    esac
    [ -s "$d/$b.cmd" ]
}

# CPU time (user+sys) of all waited-for children so far, in ms: the second line of the bash builtin `times`, read from a file (a subshell would not see the children)
cpu_of() { awk 'NR==2 { f=0; for (i=1;i<=2;i++) { split($i,a,/[ms]/); f+=a[1]*60000+a[2]*1000 } printf "%.0f\n", f }' "$1"; }

run_cell() { # lang bench -> appends a line to raw.tsv
    local l=$1 b=$2 cmd; cmd=$(cat "$B/$l/$b.cmd" 2>/dev/null)
    if [ -z "$cmd" ]; then printf '%s\t%s\tbuild-failed\t-\t-\t-\n' "$b" "$l" >> "$R/raw.tsv"; return; fi
    local best="" bestk="" sum="" status=ok i cpu k s
    local tmo=$B/.out tmt=$B/.times prev=0 now
    local reps=$REPS; case $l in py|rb|php|fire-vm) reps=$REPS_SLOW;; esac
    for ((i = 0; i < reps; i++)); do
        times > "$tmt"; prev=$(cpu_of "$tmt")
        $cmd >"$tmo" 2>/dev/null; local rc=$?
        times > "$tmt"; now=$(cpu_of "$tmt"); cpu=$((now - prev))
        if [ $rc != 0 ]; then status=run-failed; continue; fi
        s=$(sed -n 1p "$tmo" | tr -d '\r'); k=$(sed -n 's/^kernel_us=//p' "$tmo" | tr -d '\r')
        [ -n "$sum" ] && [ "$s" != "$sum" ] && status=unstable
        sum=$s
        if [ -z "$best" ] || [ "$cpu" -lt "$best" ]; then best=$cpu; fi
        if [ -n "$k" ] && { [ -z "$bestk" ] || [ "$k" -lt "$bestk" ]; }; then bestk=$k; fi
    done
    [ -n "$best" ] || status=run-failed
    printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$b" "$l" "$status" "${sum:--}" "${best:--}" "${bestk:--}" >> "$R/raw.tsv"
    echo "  $b/$l: $status sum=${sum:--} cpu=${best:--}ms kernel_us=${bestk:--}" >&2
}

if [ $report_only = 0 ]; then
    : > "$R/raw.tsv"
    { echo "date: $(date -u +%FT%TZ)"; echo "uptime before: $(uptime)"; } > "$R/env.txt"
    for l in $langs; do
        have "$l" || { echo "skip $l: toolchain not found" >&2; continue; }
        echo "== $l" >&2
        for b in $benches; do
            if ! prep "$l" "$b"; then echo "  $b/$l: build failed (see build/$l/$b.buildlog)" >&2; fi
            run_cell "$l" "$b"
        done
    done
    echo "uptime after: $(uptime)" >> "$R/env.txt"
fi

# --- report
report() {
    awk -F'\t' -v langs="$ALLLANGS $CCLANGS" '
    BEGIN { n = split(langs, L, " ") }
    { st[$1,$2]=$3; sm[$1,$2]=$4; cpu[$1,$2]=$5; ker[$1,$2]=$6; if (!($1 in seen)) { seen[$1]=1; order[++nb]=$1 } ; have[$2]=1 }
    function cell(b, l, arr, ref, isk,   v) {
        if (!((b,l) in st)) return "-"
        if (st[b,l] != "ok") return st[b,l]
        if (sm[b,l] != sm[b,"c"] && ("c" in have)) return "WRONG"
        v = arr[b,l]; if (v == "-") return "-"
        if (isk) { v = v / 1000 }
        if (ref > 0) return sprintf("%.0f (%.1f×)", v, v/ref)
        return sprintf("%.0f", v)
    }
    function table(title, arr, isk,    b, i, l, ref, row, hdr, sep) {
        print "### " title "\n"
        hdr = "| Benchmark |"; sep = "|---|"
        for (i = 1; i <= n; i++) if (L[i] in have) { hdr = hdr " " L[i] " |"; sep = sep "---:|" }
        print hdr; print sep
        for (b = 1; b <= nb; b++) {
            if (order[b] == "hello") continue
            ref = 0; if ((order[b],"c") in st && st[order[b],"c"] == "ok") { ref = arr[order[b],"c"]; if (isk) ref = ref / 1000 }
            row = "| " order[b] " |"
            for (i = 1; i <= n; i++) if (L[i] in have) row = row " " cell(order[b], L[i], arr, ref, isk) " |"
            print row
        }
        print ""
    }
    END {
        table("Total CPU time (user+sys) incl. start-up, ms, minimum of the runs (factor relative to C)", cpu, 0)
        table("Core loop, measured inside the program (wall clock), ms (factor relative to C)", ker, 1)
        if ("hello" in seen) {
            print "### Start-up: empty program (print 0), CPU ms\n"
            hdr = "|"; sep = "|"; row = "|"
            for (i = 1; i <= n; i++) if (L[i] in have) { hdr = hdr " " L[i] " |"; sep = sep "---:|"; row = row " " (("hello",L[i]) in cpu ? cpu["hello",L[i]] : "-") " |" }
            print hdr; print sep; print row; print ""
        }
    }' "$R/raw.tsv"
}
report > "$R/table.md"
cat "$R/table.md"
