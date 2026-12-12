# compare.awk <legacy dump> <derived dump>: what the derived schema has that the legacy table does not (+) and the other way round (-).
# Both dumps are `forge-c markup-schema --sort`. Writes one record per difference: "<section> TAB <- or + line>"; run.sh sorts and groups them.
function key(l) { split(l, w, " "); return w[1] " " w[2] }
FNR == 1 { side++ }
/^[^ ]/ { cur = key($0); next }
/^ / { sub(/^  /, ""); seen[side, cur, $0] = 1; lines[cur SUBSEP $0] = 1; next }
END {
    for (ck in lines) {
        split(ck, p, SUBSEP); k = p[1]; l = p[2]
        if (seen[1, k, l] && !seen[2, k, l]) printf "%s\t- %s\n", k, l
        else if (!seen[1, k, l] && seen[2, k, l]) printf "%s\t+ %s\n", k, l
    }
}
