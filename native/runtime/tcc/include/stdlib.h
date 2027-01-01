/* fire: stdlib.h for TinyCC on Windows - its own (the next one of the include path), with the functions of C99 msvcrt.dll has under another name. */
#ifndef FIRE_TCC_STDLIB_H
#define FIRE_TCC_STDLIB_H
#include_next <stdlib.h>
#define strtoll _strtoi64
#define strtoull _strtoui64
#endif
