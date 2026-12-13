# Scans .fire sources of the UI packages: the classes (with their base class) and their public instance fields and lambdas whose names start with a
# capital letter (the convention for what the markup can set: `public defined int Indent`, `public lambda OnSelect`).
# Output: "C <class> <base>" per class, "P <class> <name>" per public field, "E <class> <name>" per public lambda (event), "N"/"Q": the same
# without `public` (private: the generated code cannot set it).
# Skipped: static members, methods and properties with a body (a `(` before an `=` or a `{`), lines inside a method body (deeper than a member).
/^[ \t]*(public[ \t]+|abstract[ \t]+)*class[ \t]+[A-Za-z_][A-Za-z0-9_]*/ {
    line = $0
    sub(/^[ \t]*(public[ \t]+|abstract[ \t]+)*class[ \t]+/, "", line)
    name = line; sub(/[^A-Za-z0-9_].*$/, "", name)
    base = ""
    if (match(line, /:[ \t]*[A-Za-z_][A-Za-z0-9_.]*/)) { base = substr(line, RSTART + 1, RLENGTH - 1); gsub(/[ \t]/, "", base); n = split(base, parts, "."); base = parts[n] }
    cls = name; depth = 0; seen = 0
    print "C", cls, (base == "" ? "-" : base)
}
{
    if (cls == "") next
    line = $0
    sub(/\/\/.*$/, "", line)
    if (depth == 1 && line ~ /^[ \t]+[A-Za-z_]/ && line !~ /static|override|abstract|const|construct|return|^[ \t]*(class|enum|if|for|foreach|while)[ \t]/) {
        vis = (line ~ /^[ \t]*public[ \t]/) ? "public" : "private"
        decl = line; sub(/^[ \t]*(public|private|protected)[ \t]+/, "", decl)
        pre = decl; sub(/[=({].*$/, "", pre)
        if (decl !~ /^[^=({]*[=]/ && pre != decl && decl ~ /^[^=]*[({]/) { } # method or property with a body: no field
        else {
            sub(/[ \t]+$/, "", pre)
            m = split(pre, w, /[ \t]+/)
            nm = w[m]; sub(/\[[^\]]*\]$/, "", nm)   # (an array: `public int Start[]`)
            if (nm ~ /^[A-Z][A-Za-z0-9_]*$/ && m >= 2) {
                if (pre ~ /(^|[ \t])lambda([<][^ ]*)?[ \t]/ || w[m - 1] ~ /^lambda/) print (vis == "public" ? "E" : "Q"), cls, nm
                else print (vis == "public" ? "P" : "N"), cls, nm
            }
        }
    }
    o = gsub(/\{/, "{", line); c = gsub(/\}/, "}", line)
    depth += o - c
    if (depth <= 0 && seen) cls = ""
    if (depth > 0) seen = 1
}
