# writes long.txt (40000 characters) and literals.fire: a text of 40000 characters, an array literal of 33000 elements, the resource
BEGIN {
    for (i = 0; i < 40000; i++) t = t "x"
    for (i = 0; i < 33000; i++) n = n "1,"
    printf "%s", t > (out "/long.txt")
    f = out "/literals.fire"
    print "#intwidth 16" > f
    print "var a = \"" t "\"" > f
    print "var b = [" n "1]" > f
    print "var c = new Resource(\"long.txt\").Text()" > f
    print "var d = new Resource(\"long.txt\").Bytes()" > f
    print "var e = new Resource(\"long.txt\")" > f
}
