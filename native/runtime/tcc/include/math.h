/* fire: math.h for TinyCC on Windows (0.9.27) - its own (the next one of the include path), with what is missing or wrong there:
 *  - msvcrt.dll and its msvcrt.def lack functions of C99 and those of float;
 *  - rint, lrint and trunc leave a register of the FPU taken at every call (fstl for fstpl): after eight calls every number of the FPU is NaN;
 *  - fabsf, hypotf and logb are inline assembly TinyCC itself refuses. */
#ifndef FIRE_TCC_MATH_H
#define FIRE_TCC_MATH_H
#include_next <math.h>
#include <float.h>   /* (_nextafter) */
static double fire_tccRound(double x) {   /* (half to even, as the others do in the usual mode) */
    double whole = floor(x), rest = x - whole;
    if (!(rest >= 0)) return x;   /* (NaN, infinite) */
    if (rest > 0.5 || (rest == 0.5 && fmod(whole, 2.0) != 0)) whole += 1;
    return _copysign(whole, x);
}
static double fire_tccTrunc(double x) { return x < 0 ? ceil(x) : floor(x); }
static int fire_tccIlogb(double x) { int e = 0; frexp(x, &e); return e - 1; }
static double fire_tccLog1p(double x) { double u = 1.0 + x; return u == 1.0 ? x : log(u) * x / (u - 1.0); }
#define nearbyint(x) fire_tccRound(x)
#define nearbyintf(x) ((float)fire_tccRound(x))
#define rint(x) fire_tccRound(x)
#define rintf(x) ((float)fire_tccRound(x))
#define lrint(x) ((long)fire_tccRound(x))
#define lrintf(x) ((long)fire_tccRound(x))
#define llrint(x) ((long long)fire_tccRound(x))
#define trunc(x) fire_tccTrunc(x)
#define truncf(x) ((float)fire_tccTrunc(x))
#define ilogb(x) fire_tccIlogb(x)
#define logb(x) ((double)fire_tccIlogb(x))
#define logbf(x) ((float)fire_tccIlogb(x))
#define log1p(x) fire_tccLog1p(x)
#define log1pf(x) ((float)fire_tccLog1p(x))
#define copysign(x, y) _copysign(x, y)
#define nextafter(x, y) _nextafter(x, y)
#define hypotf(x, y) ((float)_hypot(x, y))
#define fabsf(x) ((float)fabs(x))
#define acosf(x) ((float)acos(x))
#define asinf(x) ((float)asin(x))
#define atanf(x) ((float)atan(x))
#define atan2f(y, x) ((float)atan2(y, x))
#define ceilf(x) ((float)ceil(x))
#define cosf(x) ((float)cos(x))
#define coshf(x) ((float)cosh(x))
#define expf(x) ((float)exp(x))
#define floorf(x) ((float)floor(x))
#define fmodf(x, y) ((float)fmod(x, y))
#define logf(x) ((float)log(x))
#define log10f(x) ((float)log10(x))
#define powf(x, y) ((float)pow(x, y))
#define sinf(x) ((float)sin(x))
#define sinhf(x) ((float)sinh(x))
#define sqrtf(x) ((float)sqrt(x))
#define tanf(x) ((float)tan(x))
#define tanhf(x) ((float)tanh(x))
#endif
