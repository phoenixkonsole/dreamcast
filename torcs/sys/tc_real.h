/* Put before every file of berniw and inferno by the Makefile: the SH4 reckons with double many times slower than with float,
   and their path over the track does not need it. What they share with TORCS comes first and stays as it is.
   (c) 2026 Pascal Papara, GPL v2 or later */
#ifndef TC_REAL_H
#define TC_REAL_H
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <iostream>
#include <tgf.h>
#include <track.h>
#include <car.h>
#include <raceman.h>
#include <robot.h>
#include <robottools.h>
#define double float
#define vec2d v2t<float>
#define vec3d v3t<float>
#define sqrt(x) sqrtf(x)
#define atan2(y, x) atan2f(y, x)
#define asin(x) asinf(x)
#define exp(x) expf(x)
#define pow(x, y) powf(x, y)
#endif
