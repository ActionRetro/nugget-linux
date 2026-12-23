/*
 * libm040: the math functions for the 68040 Macs (the Color Classic's LC
 * 575 board), preloaded over glibc's libm there (/etc/ld.so.preload, set
 * by rcS on a 68040 only).
 *
 * Debian's m68k libm is built for the 68881/68882: sin, exp, log, pow,
 * floor and the rest use the FPU's own instructions (fsin, fetox, flogn,
 * fint, fintrz...). The 68040's FPU hasn't those -- each traps, done in
 * software by the kernel (fpsp040), hundreds of times slower than the
 * 68882 does it. These are fdlibm's (Sun's, freely redistributable: its
 * sources fetched by make-libm040.sh, never committed), all plain
 * arithmetic the 68040 does itself; this file their standard names, the
 * float and C99 ones fdlibm hasn't, and sqrt in the 68040's own fsqrt.
 * The SE/30 keeps glibc's: its 68882 does them in hardware, faster still.
 */
#include "fdlibm.h"

double __ieee754_acos(double), __ieee754_asin(double), __ieee754_atan2(double, double);
double __ieee754_cosh(double), __ieee754_exp(double), __ieee754_fmod(double, double);
double __ieee754_hypot(double, double), __ieee754_log(double), __ieee754_log10(double);
double __ieee754_pow(double, double), __ieee754_remainder(double, double);
double __ieee754_sinh(double);

#define EXPORT

/* ---- double: fdlibm's own, by their names ---- */

EXPORT double acos(double x) { return __ieee754_acos(x); }
EXPORT double asin(double x) { return __ieee754_asin(x); }
EXPORT double atan2(double y, double x) { return __ieee754_atan2(y, x); }
EXPORT double cosh(double x) { return __ieee754_cosh(x); }
EXPORT double exp(double x) { return __ieee754_exp(x); }
EXPORT double fmod(double x, double y) { return __ieee754_fmod(x, y); }
EXPORT double hypot(double x, double y) { return __ieee754_hypot(x, y); }
EXPORT double log(double x) { return __ieee754_log(x); }
EXPORT double log10(double x) { return __ieee754_log10(x); }
EXPORT double pow(double x, double y) { return __ieee754_pow(x, y); }
EXPORT double remainder(double x, double y) { return __ieee754_remainder(x, y); }
EXPORT double sinh(double x) { return __ieee754_sinh(x); }
/* (the 68040 has fsqrt: in hardware) */
EXPORT double sqrt(double x) { return __builtin_sqrt(x); }

/* ---- C99's, which fdlibm hasn't ---- */

EXPORT double trunc(double x) { return x < 0 ? ceil(x) : floor(x); }
/* (halves away from 0; 0.49999999999999994 to 0, not x + 0.5's 1; the sign kept) */
EXPORT double round(double x)
{
	double a = fabs(x), t;

	if (!(a < 4503599627370496.0))	/* (2^52: already whole; inf, nan) */
		return x;
	t = floor(a);
	if (a - t >= 0.5)
		t += 1.0;
	return copysign(t, x);
}
EXPORT long lround(double x) { return (long)round(x); }
/* (a whole double to a long long in two 32-bit halves: C's (long long)
 * cast is libgcc's __fixdfdi, its fintrz a 68040 trap) */
static long long ToLL(double r)
{
	double hi, lo;

	if (fabs(r) < 2147483648.0)
		return (long)r;
	hi = floor(r / 4294967296.0);
	lo = r - hi * 4294967296.0;	/* (0 .. 2^32-1, whole) */
	return (long long)(long)hi * 4294967296LL +
	       (long long)((unsigned long)(long)(lo - 2147483648.0) ^ 0x80000000UL);
}
EXPORT long long llround(double x) { return ToLL(round(x)); }
EXPORT long lrint(double x) { return (long)rint(x); }
EXPORT long long llrint(double x) { return ToLL(rint(x)); }
EXPORT double nearbyint(double x) { return rint(x); }
EXPORT double exp2(double x) { return __ieee754_pow(2.0, x); }
EXPORT double log2(double x) { return __ieee754_log(x) * 1.44269504088896340736; }
EXPORT double exp10(double x) { return __ieee754_pow(10.0, x); }
EXPORT double fdim(double x, double y) { return x > y ? x - y : 0.0; }
EXPORT void sincos(double x, double *s, double *c) { *s = sin(x); *c = cos(x); }

/* ---- float: each the double's, made float ---- */

/* (through memory: a float's result made a float -- the FPU's 80 bits else,
 * expf(-700) not 0 as glibc's) */
static float F(double d) { volatile float f = (float)d; return f; }
#define F1(name, d)	EXPORT float name(float x) { return F(d((double)x)); }
#define F2(name, d)	EXPORT float name(float x, float y) { return F(d((double)x, (double)y)); }
F1(sinf, sin) F1(cosf, cos) F1(tanf, tan) F1(asinf, asin) F1(acosf, acos) F1(atanf, atan)
F1(sinhf, sinh) F1(coshf, cosh) F1(tanhf, tanh) F1(expf, exp) F1(expm1f, expm1)
F1(logf, log) F1(log10f, log10) F1(log1pf, log1p) F1(log2f, log2) F1(exp2f, exp2)
F1(floorf, floor) F1(ceilf, ceil) F1(truncf, trunc) F1(roundf, round) F1(rintf, rint)
F1(nearbyintf, nearbyint) F1(cbrtf, cbrt)
F2(atan2f, atan2) F2(powf, pow) F2(fmodf, fmod) F2(hypotf, hypot) F2(remainderf, remainder)
EXPORT float sqrtf(float x) { return __builtin_sqrtf(x); }
EXPORT long lroundf(float x) { return lround((double)x); }
EXPORT long lrintf(float x) { return lrint((double)x); }
EXPORT float modff(float x, float *ip) { double i, f = modf((double)x, &i); *ip = (float)i; return (float)f; }
EXPORT float frexpf(float x, int *e) { return (float)frexp((double)x, e); }
EXPORT float ldexpf(float x, int e) { return (float)ldexp((double)x, e); }
EXPORT float scalbnf(float x, int e) { return (float)scalbn((double)x, e); }
EXPORT void sincosf(float x, float *s, float *c) { *s = (float)sin((double)x); *c = (float)cos((double)x); }
