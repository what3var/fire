# Compares the public Pascal-case fields and lambdas of the UI classes (scan.awk) with what the markup schema offers (`forge serve` markupAttributes):
#   awk -f compare.awk tags.txt scan.txt serve.out
# tags.txt: the class names in the order of the requests (id = line + 1); scan.txt: the lines of scan.awk; serve.out: the answers.
# Output (each line once, sorted by the caller):
#   missing <Class>.<Name>   a public field or lambda of the class (or a base class) that the markup cannot set (an Element one: `missing Element.<Name>`)
#   noelement <Class>        a class derived from Element that is no element of the markup
#   private <Tag>.<Name>     an attribute of the schema whose field is not `public` (the generated code cannot set it: error TC012)
#   extra <Tag>.<Name>       an attribute of the schema that no public field or lambda of the class (or a base class) has
FILENAME == ARGV[1] { tag[FNR + 1] = $1; next }
FILENAME == ARGV[2] {
    if ($1 == "C") { base[$2] = $3; classes[$2] = 1 }
    else if ($1 == "P") { own[$2, $3] = 1; ownlist[$2] = ownlist[$2] " " $3 }
    else if ($1 == "E") { own[$2, $3] = 1; ownlist[$2] = ownlist[$2] " " $3 }
    else if ($1 == "N" || $1 == "Q") priv[$2, $3] = 1
    next
}
{
    if (!match($0, /"id":[0-9]+/)) next
    id = substr($0, RSTART + 5, RLENGTH - 5) + 0
    if (!(id in tag) || $0 !~ /"known":true/) next
    t = tag[id]; known[t] = 1
    rest = $0
    while (match(rest, /\{"name":"[^"]*","kind":"[a-z]+"/)) {
        item = substr(rest, RSTART, RLENGTH); rest = substr(rest, RSTART + RLENGTH)
        nm = item; sub(/^\{"name":"/, "", nm); sub(/".*$/, "", nm)
        attr[t, nm] = 1; attrlist[t] = attrlist[t] " " nm
    }
}
END {
    for (c in classes) {
        chain = ""; for (a = c; a != "" && a != "-" && (a in classes) && index(chain, " " a " ") == 0; a = base[a]) chain = chain " " a " "
        isElement = index(chain, " Element ") > 0
        if (!(c in known)) { if (isElement && c != "Element") print "noelement " c; continue }
        n = split(chain, ch, " ")
        for (i = 1; i <= n; i++) {
            a = ch[i]; m = split(ownlist[a], names, " ")
            for (j = 1; j <= m; j++) if (!((c, names[j]) in attr)) print "missing " (a == "Element" ? "Element" : c) "." names[j]
        }
        m = split(attrlist[c], names, " ")
        for (j = 1; j <= m; j++) {
            nm = names[j]; found = (nm == "Name") || index(nm, ".") > 0
            for (i = 1; i <= n && !found; i++) if ((ch[i], nm) in own) found = 1
            if (!found) { for (i = 1; i <= n; i++) if ((ch[i], nm) in priv) found = 2; print (found == 2 ? "private " : "extra ") c "." nm }
        }
    }
}
