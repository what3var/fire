#!/bin/sh
# gcc with the messages of a large program: warnings in front of and behind an error (NOISY=error: it fails)
cat >&2 <<'M'
a.c: In function 'one':
a.c:3:5: warning: unused variable 'x' [-Wunused-variable]
    3 | int x;
      |     ^
a.c:4:5: note: of the warning
In function 'inlinee',
    inlined from 'one' at a.c:12345:7:
a.c:12340:3: warning: a source line whose number fills its column
12340 |   inlinee();
      |   ^~~~~~~
In file included from lib.h:27,
                 from a.c:1:
/usr/include/lib.h: In function 'inlinee':
/usr/include/lib.h:672:14: note: of that warning, elsewhere
  672 | extern int lib;
M
[ "$NOISY" = error ] || exec gcc "$@"
cat >&2 <<'M'
a.c: In function 'two':
a.c:9:1: warning: label 'U1' defined but not used [-Wunused-label]
    9 | U1:
In file included from lib.h:27:
/usr/include/lib.h: In function 'inlinee':
/usr/include/lib.h:672:14: note: of that warning, elsewhere
a.c:10:9: error: label 'U2' used but not defined
   10 |         goto U2;
      |         ^~~~
a.c:11:9: note: of the error
In function 'inlinee',
    inlined from 'two' at a.c:12345:7:
a.c:12340:3: error: inlined
12340 |   inlinee();
      |   ^~~~~~~
b.c: In function 'three':
b.c:1:1: warning: the last one
M
exit 1
