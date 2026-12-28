#!/bin/sh
# gcc with the messages of a large program: warnings in front of and behind an error (NOISY=error: it fails)
cat >&2 <<'M'
a.c: In function 'one':
a.c:3:5: warning: unused variable 'x' [-Wunused-variable]
    3 | int x;
      |     ^
a.c:4:5: note: of the warning
M
[ "$NOISY" = error ] || exec gcc "$@"
cat >&2 <<'M'
a.c: In function 'two':
a.c:9:1: warning: label 'U1' defined but not used [-Wunused-label]
    9 | U1:
a.c:10:9: error: label 'U2' used but not defined
   10 |         goto U2;
      |         ^~~~
a.c:11:9: note: of the error
b.c: In function 'three':
b.c:1:1: warning: the last one
M
exit 1
