/* The few functions of PLIB's sg.h that the physics of TORCS uses, written anew.
   (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include <math.h>
#include <string.h>
typedef float sgFloat;
typedef sgFloat sgVec2[2], sgVec3[3], sgVec4[4], sgMat4[4][4];
static inline void sgAddVec2(sgVec2 d, const sgVec2 a) { d[0] += a[0]; d[1] += a[1]; }
static inline void sgAddVec2(sgVec2 d, const sgVec2 a, const sgVec2 b) { d[0] = a[0] + b[0]; d[1] = a[1] + b[1]; }
static inline void sgSubVec2(sgVec2 d, const sgVec2 a) { d[0] -= a[0]; d[1] -= a[1]; }
static inline void sgSubVec2(sgVec2 d, const sgVec2 a, const sgVec2 b) { d[0] = a[0] - b[0]; d[1] = a[1] - b[1]; }
static inline void sgCopyVec2(sgVec2 d, const sgVec2 a) { d[0] = a[0]; d[1] = a[1]; }
static inline void sgScaleVec2(sgVec2 d, const sgVec2 a, float s) { d[0] = a[0] * s; d[1] = a[1] * s; }
static inline float sgScalarProductVec2(const sgVec2 a, const sgVec2 b) { return a[0] * b[0] + a[1] * b[1]; }
static inline float sgLengthVec2(const sgVec2 a) { return sqrtf(a[0] * a[0] + a[1] * a[1]); }
static inline void sgNormaliseVec2(sgVec2 a) { float l = sgLengthVec2(a); if (l > 0) { a[0] /= l; a[1] /= l; } }
static inline void sgFullXformPnt3(sgVec3 p, const sgMat4 m) {
    float x = p[0], y = p[1], z = p[2], w = 1 / (x * m[0][3] + y * m[1][3] + z * m[2][3] + m[3][3]);
    for (int k = 0; k < 3; k++) p[k] = (x * m[0][k] + y * m[1][k] + z * m[2][k] + m[3][k]) * w;
}
/* rows: right, ahead, up, place; h turns about z, p about x, r about y, in degrees */
static inline void sgMakeCoordMat4(sgMat4 m, float x, float y, float z, float h, float p, float r) {
    const float k = 3.14159265f / 180; float ch = cosf(h * k), sh = sinf(h * k), cp = cosf(p * k), sp = sinf(p * k), cr = cosf(r * k), sr = sinf(r * k);
    m[0][0] = ch * cr - sh * sr * sp; m[0][1] = cr * sh + sr * sp * ch; m[0][2] = -sr * cp; m[0][3] = 0;
    m[1][0] = -sh * cp; m[1][1] = ch * cp; m[1][2] = sp; m[1][3] = 0;
    m[2][0] = sr * ch + sh * cr * sp; m[2][1] = sr * sh - sp * ch * cr; m[2][2] = cr * cp; m[2][3] = 0;
    m[3][0] = x; m[3][1] = y; m[3][2] = z; m[3][3] = 1;
}
