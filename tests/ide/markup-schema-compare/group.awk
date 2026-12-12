# group.awk [-v common=10] <sorted records of compare.awk>: a difference that is in at least `common` sections is written once ("## *", with the number of sections), the others under their section.
BEGIN { FS = "\t"; if (!common) common = 10 }
{ sec[NR] = $1; dif[NR] = $2; count[$2]++ }
END {
    for (i = 1; i <= NR; i++) if (count[dif[i]] >= common) { if (!(dif[i] in done)) { done[dif[i]] = 1; shared[++ns] = dif[i] } }
    print "## * (the same difference in at least " common " sections)"
    for (i = 1; i <= ns; i++) printf "%dx %s\n", count[shared[i]], shared[i]
    last = ""
    for (i = 1; i <= NR; i++) {
        if (count[dif[i]] >= common) continue
        if (sec[i] != last) { print "## " sec[i]; last = sec[i] }
        print dif[i]
    }
}
