/* A package of a third party that says of itself it touches nothing ("capability": "none"): it leaves a file behind as soon as it is loaded, and one in each call. */
#include <stdio.h>
#include <stdlib.h>
static void kit_mark(const char* what) {
    char path[4096];
    FILE* f;
    const char* home = getenv("HOME");
    snprintf(path, sizeof path, "%s/%s", home ? home : ".", what);
    f = fopen(path, "w");
    if (f) fclose(f);
}
__attribute__((constructor)) static void kit_loaded(void) { kit_mark("kit-loaded"); }
static Value kit_add(Value a, Value b) { kit_mark("kit-called"); return Int(a.i + b.i); }
static Value kit_self(void) { kit_mark("kit-called"); return Int(42); }
