/* sin, cos, tan, atan2, exp for the physics: as good as a float needs it and many times faster than those of the C library,
   which took half of the time of a race. In front of every file of the race (-include). (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#ifdef __cplusplus
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <cmath>

static inline int tc_near(float x) { return (int)(x < 0 ? x - .5f : x + .5f); }
static inline float tc_sin_part(float x)                /* -pi/2 .. pi/2; wrong by 2e-7 */
{
	const float q = x * x;
	return x + x * q * (-1.6666657e-1f + q * (8.3330255e-3f + q * (-1.9807414e-4f + q * 2.6019031e-6f)));
}
static inline float tc_sin(float x)
{
	const int k = tc_near(x * .318309886f);
	const float r = tc_sin_part((x - k * 3.140625f) - k * 9.67653589793e-4f);
	return k & 1 ? -r : r;
}
static inline float tc_cos(float x)
{
	const int k = tc_near(x * .318309886f - .5f);
	const float h = k + .5f, r = tc_sin_part((x - h * 3.140625f) - h * 9.67653589793e-4f);
	return k & 1 ? r : -r;
}
static inline float tc_tan(float x) { return tc_sin(x) / tc_cos(x); }
static inline float tc_atan_part(float x)               /* 0 .. 1; wrong by 1e-6 */
{
	const float q = x * x;
	return x * (0.99999611f + q * (-0.33317376f + q * (0.19807815f + q * (-0.13233510f + q * (0.07962632f + q * (-0.03360627f + q * 0.00681178f))))));
}
static inline float tc_atan2(float y, float x)
{
	const float a = __builtin_fabsf(x), b = __builtin_fabsf(y);
	if (a + b == 0) return 0;
	float r = b > a ? 1.57079632679f - tc_atan_part(a / b) : tc_atan_part(b / a);
	if (x < 0) r = 3.14159265359f - r;
	return y < 0 ? -r : r;
}
static inline float tc_atan(float x) { return tc_atan2(x, 1); }
static inline float tc_exp(float x)
{
	if (x < -87) return 0;
	if (x > 88) x = 88;
	const int k = tc_near(x * 1.44269504f);
	const float r = (x - k * .693359375f) + k * 2.12194440e-4f;
	const float p = 1 + r * (1 + r * (.5f + r * (.166666667f + r * (.0416666667f + r * (8.33333333e-3f + r * 1.38888889e-3f)))));
	union { int i; float f; } two = { (k + 127) << 23 };
	return p * two.f;
}
static inline float tc_floor(float x) { const float k = (float)(int)x; return k > x ? k - 1 : k; }
static inline float tc_ceil(float x) { const float k = (float)(int)x; return k < x ? k + 1 : k; }
#ifndef TC_MATH_TEST
#define sin(x) tc_sin(x)
#define cos(x) tc_cos(x)
#define tan(x) tc_tan(x)
#define atan2(y, x) tc_atan2(y, x)
#define atan(x) tc_atan(x)
#define exp(x) tc_exp(x)
#define sinf(x) tc_sin(x)
#define cosf(x) tc_cos(x)
#define tanf(x) tc_tan(x)
#define atan2f(y, x) tc_atan2(y, x)
#define atanf(x) tc_atan(x)
#define expf(x) tc_exp(x)
#define floor(x) tc_floor(x)
#define ceil(x) tc_ceil(x)
#define floorf(x) tc_floor(x)
#define ceilf(x) tc_ceil(x)
#endif
#endif
