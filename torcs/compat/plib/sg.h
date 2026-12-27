/* The few lines of vectors that the simulation of TORCS takes from PLIB, with the same names and conventions.
   (c) 2026 Pascal Papara, GPL v2 or later */
#ifndef TC_SG_H
#define TC_SG_H
#include <math.h>
#include <float.h>
#include <string.h>
typedef float SGfloat;
typedef SGfloat sgVec2[2];
typedef SGfloat sgVec3[3];
typedef SGfloat sgVec4[4];
typedef SGfloat sgMat4[4][4];
static inline void sgCopyVec2(sgVec2 d, const sgVec2 s) { d[0] = s[0]; d[1] = s[1]; }
static inline void sgAddVec2(sgVec2 d, const sgVec2 s) { d[0] += s[0]; d[1] += s[1]; }
static inline void sgAddVec2(sgVec2 d, const sgVec2 a, const sgVec2 b) { d[0] = a[0] + b[0]; d[1] = a[1] + b[1]; }
static inline void sgSubVec2(sgVec2 d, const sgVec2 s) { d[0] -= s[0]; d[1] -= s[1]; }
static inline void sgSubVec2(sgVec2 d, const sgVec2 a, const sgVec2 b) { d[0] = a[0] - b[0]; d[1] = a[1] - b[1]; }
static inline void sgScaleVec2(sgVec2 d, SGfloat f) { d[0] *= f; d[1] *= f; }
static inline void sgScaleVec2(sgVec2 d, const sgVec2 s, SGfloat f) { d[0] = s[0] * f; d[1] = s[1] * f; }
static inline SGfloat sgScalarProductVec2(const sgVec2 a, const sgVec2 b) { return a[0] * b[0] + a[1] * b[1]; }
static inline SGfloat sgLengthVec2(const sgVec2 v) { return sqrtf(v[0] * v[0] + v[1] * v[1]); }
static inline void sgNormaliseVec2(sgVec2 v) { SGfloat l = sgLengthVec2(v); if (l > 0) sgScaleVec2(v, 1 / l); }
static inline void sgFullXformPnt3(sgVec3 d, const sgVec3 s, const sgMat4 m) {
    SGfloat a = s[0], b = s[1], c = s[2], w = 1 / (a * m[0][3] + b * m[1][3] + c * m[2][3] + m[3][3]);
    for (int i = 0; i < 3; i++) d[i] = (a * m[0][i] + b * m[1][i] + c * m[2][i] + m[3][i]) * w;
}
static inline void sgFullXformPnt3(sgVec3 d, const sgMat4 m) { sgVec3 s = { d[0], d[1], d[2] }; sgFullXformPnt3(d, s, m); }
/* heading round z, pitch round x, roll round y, all in degrees */
static inline void sgMakeCoordMat4(sgMat4 m, SGfloat x, SGfloat y, SGfloat z, SGfloat h, SGfloat p, SGfloat r) {
    const SGfloat k = (SGfloat)(M_PI / 180);
    SGfloat ch = cosf(h * k), sh = sinf(h * k), cp = cosf(p * k), sp = sinf(p * k), cr = cosf(r * k), sr = sinf(r * k);
    m[0][0] = ch * cr - sh * sr * sp; m[0][1] = cr * sh + sr * sp * ch; m[0][2] = -sr * cp; m[0][3] = 0;
    m[1][0] = -sh * cp; m[1][1] = ch * cp; m[1][2] = sp; m[1][3] = 0;
    m[2][0] = sr * ch + sh * cr * sp; m[2][1] = sr * sh - cr * sp * ch; m[2][2] = cr * cp; m[2][3] = 0;
    m[3][0] = x; m[3][1] = y; m[3][2] = z; m[3][3] = 1;
}
#endif
