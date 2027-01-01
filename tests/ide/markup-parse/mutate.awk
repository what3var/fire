# mutate.awk - mutants of a markup file for the test of the tolerant parser (markup-parse): `awk -v out=<folder> -v base=<name> -f mutate.awk <file.fxml>`
# writes <folder>/<base>.<n>.fxml. The mutants: the text cut before every `<` and after every `>` (and after the `<`), a stray `<`, a quote, a `>`, an `=` or
# an end tag removed after a tag, a value without its quotes. Big files: only every k-th tag (so a mutant folder stays a few thousand files).
BEGIN { RS = "\001" }
{
    t = $0
    len = length(t)
    step = int(len / 5000) + 1
    count = 0
    n = 0
    for (p = 1; p <= len; p++) {
        c = substr(t, p, 1)
        if (c == "<") {
            count++
            if (count % step != 0) continue
            w(substr(t, 1, p - 1))                                   # cut before a tag
            w(substr(t, 1, p))                                       # cut after the `<`
            w(substr(t, 1, p + 3))                                   # cut inside the name
            w(substr(t, 1, p - 1) "<" substr(t, p))                  # a stray `<` in front of a tag
            w(substr(t, 1, p - 1) " < " substr(t, p))                # a stray `<` that is text
            rest = substr(t, p)
            kill(rest, "\"", 1, p)                                   # a quote less
            kill(rest, ">", 1, p)                                    # a `>` less
            kill(rest, "=", 1, p)                                    # an `=` less
            kill(rest, "</", 2, p)                                   # an end tag less
            k = index(rest, "=\"")
            if (k > 0) w(substr(t, 1, p - 1) substr(rest, 1, k) substr(rest, k + 2))   # a value without its opening quote
        } else if (c == ">") {
            count++
            if (count % step != 0) continue
            w(substr(t, 1, p))                                       # cut after a tag
        }
    }
}
function kill(rest, what, width, p,    k) {
    k = index(rest, what)
    if (k > 0) w(substr(t, 1, p - 1) substr(rest, 1, k - 1) substr(rest, k + width))
}
function w(s) {
    n++
    printf "%s", s > (out "/" base "." n ".fxml")
    close(out "/" base "." n ".fxml")
}
